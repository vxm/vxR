"""Bounded Qwen2.5-0.5B inference for the isolated meeting worker.

Use the installed MLX affine Q4 file as data only. NumPy runs on CPU, even on
machines where importing MLX would initialize Metal. The optional decoder
keeps attention keys and values for just one utterance.
"""

import json
from pathlib import Path

import numpy as np
from safetensors import safe_open
from tokenizers import Tokenizer

MAX_CONTEXT = 768
VOCAB_ROWS = 151936
TEXT_ROWS = 151643  # Rows from here onward are control tokens or padding.
END_MESSAGE = 151645


def load_model(folder: str):
    root = Path(folder)
    config = json.loads((root / "config.json").read_text())
    required = dict(model_type="qwen2", hidden_size=896, num_hidden_layers=24,
                    num_attention_heads=14, num_key_value_heads=2, intermediate_size=4864,
                    tie_word_embeddings=True, quantization={"group_size": 64, "bits": 4},
                    rope_theta=1e6, rms_norm_eps=1e-6, vocab_size=VOCAB_ROWS,
                    eos_token_id=END_MESSAGE)
    path = root / "model.safetensors"
    if (any(config.get(k) != v for k, v in required.items())
            or path.stat().st_size > 320 << 20 or (root / "tokenizer.json").stat().st_size > 16 << 20):
        raise ValueError("Expected Qwen2.5-0.5B-Instruct-4bit")
    tokenizer = Tokenizer.from_file(str(root / "tokenizer.json"))
    if (tokenizer.get_vocab_size(with_added_tokens=False) != TEXT_ROWS
            or tokenizer.token_to_id("<|endoftext|>") != TEXT_ROWS
            or tokenizer.token_to_id("<|im_end|>") != END_MESSAGE):
        raise ValueError("Unexpected Qwen special tokens")
    return path, tokenizer


def _weights(file, key, ids=None):
    """Unpack just one projection or the selected embedding rows, low nibble first."""
    def read(suffix):
        if ids is None:
            return file.get_tensor(key + suffix)
        rows = file.get_slice(key + suffix)
        if isinstance(ids, slice):
            return rows[ids]
        return np.concatenate([rows[i:i + 1] for i in ids])

    packed = read(".weight").view(np.uint8)
    matrix = np.empty((len(packed), 2 * packed.shape[1]), np.float32)
    matrix[:, 0::2] = packed & 15
    matrix[:, 1::2] = packed >> 4
    groups = matrix.reshape(len(matrix), -1, 64)
    groups *= read(".scales")[:, :, None]
    groups += read(".biases")[:, :, None]
    return matrix


def _hidden(file, tokens, cache=None, offset=0):
    n = len(tokens)
    end = offset + n
    angles = np.arange(offset, end, dtype=np.float32)[:, None] * 1e6 ** (-np.arange(32, dtype=np.float32) / 32)
    sin, cos = np.sin(angles), np.cos(angles)
    mask = np.triu(np.full((n, n), -np.inf, np.float32), k=1)

    def norm(x, key):
        return x * file.get_tensor(key + ".weight") / np.sqrt(np.mean(x * x, axis=-1, keepdims=True) + 1e-6)

    def attention(x, prefix, layer):
        def project(key):
            name = prefix + key + "_proj"
            y = x @ _weights(file, name).T + file.get_tensor(name + ".bias")
            y = y.reshape(n, -1, 64).transpose(1, 0, 2)
            if key == "v":
                return y
            left, right = np.split(y, 2, axis=-1)
            return np.concatenate((left * cos - right * sin, right * cos + left * sin), axis=-1)

        # Two KV heads each serve seven queries. Work one head at a time to
        # keep the causal attention scratch space bounded by a single n² array.
        q, k, v = project("q"), project("k"), project("v")
        if cache is not None:
            cache[layer, 0, :, offset:end] = k
            cache[layer, 1, :, offset:end] = v
            k, v = cache[layer, :, :, :end]
        result = np.empty_like(q)
        for i, query in enumerate(q):
            scores = query @ k[i // 7].T
            scores *= 0.125  # 1 / sqrt(64)
            scores[:, offset:] += mask
            scores -= scores.max(axis=-1, keepdims=True)
            np.exp(scores, out=scores)
            scores /= scores.sum(axis=-1, keepdims=True)
            result[i] = scores @ v[i // 7]
        return result.transpose(1, 0, 2).reshape(n, -1) @ _weights(file, prefix + "o_proj").T

    h = _weights(file, "model.embed_tokens", tokens)
    for i in range(24):
        prefix = f"model.layers.{i}."
        h += attention(norm(h, prefix + "input_layernorm"), prefix + "self_attn.", i)
        x = norm(h, prefix + "post_attention_layernorm")
        gate = x @ _weights(file, prefix + "mlp.gate_proj").T
        with np.errstate(over="ignore"):
            gate /= 1 + np.exp(-gate)
        gate *= x @ _weights(file, prefix + "mlp.up_proj").T
        h += gate @ _weights(file, prefix + "mlp.down_proj").T
        del gate
    return norm(h[-1], "model.norm")


def _score(file, tokens, labels):
    hidden = _hidden(file, tokens)
    return _weights(file, "model.embed_tokens", labels) @ hidden


def _next_token(file, hidden, blocked=()):
    # The full tied vocabulary would require 520 MiB in float32. Keep just
    # one 14 MiB chunk and its highest score. Ties select the earlier token.
    best = -np.inf
    for start in range(0, VOCAB_ROWS, 4096):
        rows = slice(start, min(start + 4096, VOCAB_ROWS))
        scores = _weights(file, "model.embed_tokens", rows) @ hidden
        if not np.isfinite(scores).all():
            raise ValueError("Invalid token scores")
        for token_id in blocked:
            if start <= token_id < start + len(scores):
                scores[token_id - start] = -np.inf
        index = int(np.argmax(scores))
        if scores[index] > best:
            token, best = start + index, scores[index]
    return token


def _copied_continuations(tokens, produced):
    """Exclude the next token of a verbatim six-token copy of the input or this line."""
    if len(produced) < 5:
        return set()
    suffix = produced[-5:]
    return {context[i] for context in (tokens, produced) for i in range(5, len(context))
            if context[i-5:i] == suffix and context[i] < TEXT_ROWS}


def generate(model, prompt: str, *, max_tokens=36, guard=lambda: None) -> tuple[str, dict]:
    """Greedily decode one public line. No conversation state survives this call."""
    path, tokenizer = model
    if not 1 <= max_tokens <= 64 or not prompt.strip() or len(prompt) > 8192:
        raise ValueError("Invalid meeting utterance")
    source = tokenizer.encode(prompt).ids
    if any(t >= TEXT_ROWS for t in source):
        raise ValueError("Control token in meeting prompt")
    chat = ("<|im_start|>system\nYou are in a meeting. Say just one short, natural sentence. "
            "No speaker labels, stage directions or analysis.<|im_end|>\n"
            f"<|im_start|>user\n{prompt}<|im_end|>\n<|im_start|>assistant\n")
    tokens = tokenizer.encode(chat).ids
    count = len(tokens)
    if count + max_tokens > MAX_CONTEXT:
        raise ValueError("Meeting context exceeds 768 tokens")
    cache = np.empty((24, 2, 2, count + max_tokens, 64), np.float32)
    produced, guarded_steps = [], []
    text, stop, offset = "", "limit", 0
    with safe_open(path, framework="numpy", device="cpu") as file:
        for step in range(1, max_tokens + 1):
            guard()
            blocked = _copied_continuations(source, produced)
            if blocked:
                guarded_steps.append(step)
            token = _next_token(file, _hidden(file, tokens, cache, offset), blocked)
            if token >= TEXT_ROWS:
                stop = "eos" if token in (TEXT_ROWS, END_MESSAGE) else "special"
                break
            produced.append(token)
            text = tokenizer.decode(produced)
            if "\n" in text or "\r" in text:
                text, stop = text.splitlines()[0], "newline"
                break
            if text.rstrip(' "”').endswith((".", "!", "?")):
                stop = "sentence"
                break
            offset += len(tokens)
            tokens = [token]
    return text.strip(), dict(input_tokens=count, generated_tokens=step, stop=stop,
                              copy_guard_steps=guarded_steps)


def _context(tokenizer, prompt, choices):
    letters = "AB"
    menu = "\n".join(f"{letter}. {text}" for letter, text in zip(letters, choices))
    chat = ("<|im_start|>system\nChoose the best response based only on the evidence. "
            "Reply with one letter.<|im_end|>\n<|im_start|>user\n"
            f"{prompt}\n{menu}\nWhich response is best? Answer with the letter only."
            "<|im_end|>\n<|im_start|>assistant\n")
    ids = tokenizer.encode(chat).ids
    if len(ids) > MAX_CONTEXT:
        raise ValueError("Meeting context exceeds 768 tokens")
    return ids


def rank(model, prompt: str, choices: list[str], *, diagnostics=None, guard=lambda: None) -> tuple[int, int, int]:
    """Return aggregate, forward and reverse winners in original zero-based indices.

    Summed logits are equivalent to summing log-probabilities up to a constant.
    Reversing balances a fixed letter preference for two choices.
    """
    path, tokenizer = model
    if len(choices) != 2 or any(not c.strip() for c in choices):
        raise ValueError("Expected two choices")
    if sum(map(len, choices)) + len(prompt) > 8192 or any("<|" in s for s in [prompt, *choices]):
        raise ValueError("Invalid meeting context")
    forward = _context(tokenizer, prompt, choices)
    reverse = _context(tokenizer, prompt, choices[::-1])
    labels = [tokenizer.token_to_id(c) for c in "AB"]
    with safe_open(path, framework="numpy", device="cpu") as file:
        guard()
        a = _score(file, forward, labels)
        guard()
        b = _score(file, reverse, labels)[::-1]
    if not np.isfinite([a, b]).all():
        raise ValueError("Invalid choice scores")
    if diagnostics is not None:
        # Both margins follow the original menu order, even on the reverse pass.
        diagnostics.update(forward_margin=float(a[0] - a[1]), reverse_margin=float(b[0] - b[1]),
                           combined_margin=float((a + b)[0] - (a + b)[1]))
    return int(np.argmax(a + b)), int(np.argmax(a)), int(np.argmax(b))
