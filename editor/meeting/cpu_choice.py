"""Bounded Qwen2.5-0.5B choice scoring for the isolated meeting worker.

Use the installed MLX affine Q4 file as data only. NumPy runs on CPU, even on
machines where importing MLX would initialize Metal. Two forward passes score
the offered letters only. No generation, retained KV cache or model download.
"""

import json
from pathlib import Path

import numpy as np
from safetensors import safe_open
from tokenizers import Tokenizer


def load_model(folder: str):
    root = Path(folder)
    config = json.loads((root / "config.json").read_text())
    required = dict(model_type="qwen2", hidden_size=896, num_hidden_layers=24,
                    num_attention_heads=14, num_key_value_heads=2, intermediate_size=4864,
                    tie_word_embeddings=True, quantization={"group_size": 64, "bits": 4},
                    rope_theta=1e6, rms_norm_eps=1e-6)
    path = root / "model.safetensors"
    if (any(config.get(k) != v for k, v in required.items())
            or path.stat().st_size > 320 << 20 or (root / "tokenizer.json").stat().st_size > 16 << 20):
        raise ValueError("Expected Qwen2.5-0.5B-Instruct-4bit")
    tokenizer = Tokenizer.from_file(str(root / "tokenizer.json"))
    return path, tokenizer


def _weights(file, key, ids=None):
    """Unpack just one projection or the selected embedding rows, low nibble first."""
    def read(suffix):
        if ids is None:
            return file.get_tensor(key + suffix)
        rows = file.get_slice(key + suffix)
        return np.concatenate([rows[i:i + 1] for i in ids])

    packed = read(".weight").view(np.uint8)
    matrix = np.empty((len(packed), 2 * packed.shape[1]), np.float32)
    matrix[:, 0::2] = packed & 15
    matrix[:, 1::2] = packed >> 4
    groups = matrix.reshape(len(matrix), -1, 64)
    groups *= read(".scales")[:, :, None]
    groups += read(".biases")[:, :, None]
    return matrix


def _score(file, tokens, labels):
    n = len(tokens)
    angles = np.arange(n, dtype=np.float32)[:, None] * 1e6 ** (-np.arange(32, dtype=np.float32) / 32)
    sin, cos = np.sin(angles), np.cos(angles)
    mask = np.triu(np.full((n, n), -np.inf, np.float32), k=1)

    def norm(x, key):
        return x * file.get_tensor(key + ".weight") / np.sqrt(np.mean(x * x, axis=-1, keepdims=True) + 1e-6)

    def attention(x, prefix):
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
        result = np.empty_like(q)
        for i, query in enumerate(q):
            scores = query @ k[i // 7].T
            scores *= 0.125  # 1 / sqrt(64)
            scores += mask
            scores -= scores.max(axis=-1, keepdims=True)
            np.exp(scores, out=scores)
            scores /= scores.sum(axis=-1, keepdims=True)
            result[i] = scores @ v[i // 7]
        return result.transpose(1, 0, 2).reshape(n, -1) @ _weights(file, prefix + "o_proj").T

    h = _weights(file, "model.embed_tokens", tokens)
    for i in range(24):
        prefix = f"model.layers.{i}."
        h += attention(norm(h, prefix + "input_layernorm"), prefix + "self_attn.")
        x = norm(h, prefix + "post_attention_layernorm")
        gate = x @ _weights(file, prefix + "mlp.gate_proj").T
        with np.errstate(over="ignore"):
            gate /= 1 + np.exp(-gate)
        gate *= x @ _weights(file, prefix + "mlp.up_proj").T
        h += gate @ _weights(file, prefix + "mlp.down_proj").T
        del gate
    return _weights(file, "model.embed_tokens", labels) @ norm(h[-1], "model.norm")


def _context(tokenizer, prompt, choices):
    letters = "AB"
    menu = "\n".join(f"{letter}. {text}" for letter, text in zip(letters, choices))
    chat = ("<|im_start|>system\nChoose the best response based only on the evidence. "
            "Reply with one letter.<|im_end|>\n<|im_start|>user\n"
            f"{prompt}\n{menu}\nWhich response is best? Answer with the letter only."
            "<|im_end|>\n<|im_start|>assistant\n")
    ids = tokenizer.encode(chat).ids
    if len(ids) > 768:
        raise ValueError("Meeting context exceeds 768 tokens")
    return ids


def rank(model, prompt: str, choices: list[str]) -> tuple[int, int, int]:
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
        a = _score(file, forward, labels)
        b = _score(file, reverse, labels)[::-1]
    if not np.isfinite([a, b]).all():
        raise ValueError("Invalid choice scores")
    return int(np.argmax(a + b)), int(np.argmax(a)), int(np.argmax(b))
