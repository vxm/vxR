"""Ask a local oMLX model to choose among independently simulated yields.

The solver supplies the only allowed actions. The model may decline. Replay
uses the recorded IDs and never needs a running model.
"""

import argparse
import base64
import contextlib
import http.client
import json
import math
import os
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import wave
import zlib
from pathlib import Path


FIELDS = ("count", "radius", "speed", "gap", "seed", "opposing")
MODEL = "Qwen2.5-0.5B-Instruct-4bit"
VISION_MODEL = "SmolVLM-500M-Instruct-4bit"
OMLX_CLI = "/Applications/oMLX.app/Contents/MacOS/omlx-cli"
MAX_WEIGHTS = 750 * 1024 * 1024
SERVER_GRACE = 5
INSTRUCTION = (
    "Choose one action at a doorway. Save time for the group. Prefer higher net "
    "time saved, fewer delayed people and lower cost to the person yielding. "
    "The simulation compares the next 90 ticks against no yield. Net counts "
    "time saved across all people. A negative cost means a saving. "
    "Reply with exactly one option letter."
)


def compact(value):
    return json.dumps(value, separators=(",", ":"), allow_nan=False)


def weight_size(directory):
    """Bound the entire supplied model library without reading the tensors."""
    size = 0
    for path in directory.rglob("*"):
        if path.is_symlink() and path.is_dir():
            raise ValueError("Nested model directory links are not supported")
        if path.suffix.lower() == ".safetensors":
            size += path.stat().st_size
            if size > MAX_WEIGHTS:
                raise ValueError("Model library exceeds 750 MiB")
    if size == 0:
        raise ValueError("No local model weights")
    return size


def wait_ready(server, port, model):
    while server.poll() is None:
        client = http.client.HTTPConnection("127.0.0.1", port, timeout=2)
        try:
            client.request("GET", "/v1/models")
            reply = client.getresponse()
            if reply.status == 200:
                models = json.loads(reply.read(65537))["data"]
                if not any(item["id"] == model for item in models):
                    raise ValueError("Missing requested local model")
                return
            if reply.status != 503:
                raise RuntimeError("Unexpected local oMLX status")
        except (ConnectionError, socket.timeout):
            pass  # The server is still binding the socket or loading the catalog.
        finally:
            client.close()
        time.sleep(.2)
    raise RuntimeError("Local oMLX exited during startup")


@contextlib.contextmanager
def local_server(args, log):
    if not args.isolated_models:
        yield
        return
    server = None
    with tempfile.TemporaryDirectory(prefix="vxr-omlx-") as base:
        try:
            models = args.isolated_models.expanduser().resolve(strict=True)
            size = weight_size(models)
            with socket.socket() as sock:
                sock.bind(("127.0.0.1", 0))
                args.port = sock.getsockname()[1]
            # Keep the normal account, cache and tokens out of this server.
            env = dict(PATH="/usr/bin:/bin:/usr/sbin:/sbin", HOME=base, TMPDIR=base,
                       HF_HOME=base+"/hf", HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1",
                       OMP_NUM_THREADS="1", OPENBLAS_NUM_THREADS="1", VECLIB_MAXIMUM_THREADS="1")
            command = [OMLX_CLI, "serve", "--host", "127.0.0.1", "--port", str(args.port),
                       "--base-path", base, "--model-dir", str(models),
                       "--max-concurrent-requests", "1", "--memory-guard", "safe", "--no-cache"]
            print(compact(dict(event="server_start", model=args.model, port=args.port,
                               weight_bytes=size)), file=log, flush=True)
            server = subprocess.Popen(command, env=env, cwd=base, stdin=subprocess.DEVNULL,
                                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            wait_ready(server, args.port, args.model)
            yield
        except Exception as exc:
            print(compact(dict(event="server_session_failed", error=type(exc).__name__)),
                  file=log, flush=True)
            raise
        finally:
            if server is not None:
                if server.poll() is None:
                    try:
                        server.terminate()
                        server.wait(timeout=SERVER_GRACE)
                    except subprocess.TimeoutExpired:
                        pass
                    finally:
                        # Also reap the child if the global deadline fires
                        # while waiting for its graceful shutdown.
                        if server.poll() is None:
                            server.kill()
                            server.wait()
                print(compact(dict(event="server_stop", status=server.returncode)),
                      file=log, flush=True)


def sensor_files(eye, tick, log):
    """Encode the engine's own sensor data, never screen or system audio."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    w, h = eye["width"], eye["height"]
    rgb = bytes.fromhex(eye["rgb"])
    pcm = bytes.fromhex(eye["pcm"])
    if (w, h) != (224, 140) or len(rgb) != w*h*3 or len(pcm) != 33600:
        raise ValueError("Unexpected agent observation dimensions")
    scan = b"".join(b"\0"+rgb[i:i+w*3] for i in range(0, len(rgb), w*3))
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(scan)) + chunk(b"IEND", b""))
    prefix = Path(log).stem + "-t%d-agent%d" % (tick-1, eye["id"])
    path = Path(log).parent / prefix
    with open(str(path)+".png", "xb") as image:
        image.write(png)
    with open(str(path)+".wav", "xb") as sound, wave.open(sound, "wb") as wav:
        wav.setparams((2, 2, 24000, 0, "NONE", "NONE"))
        wav.writeframes(pcm)
    return png, prefix


def ask(options, args, observation=None):
    lines = []
    for letter, offer in options.items():
        lines.append(
            f"{letter}. Person {offer['actor']} yields to {offer['other']}. "
            f"Net saved {offer['net']} ticks, delayed {offer['hurt']} people, "
            f"cost {offer['cost']} ticks, recipient saves {offer['gain']} ticks."
        )
    lines.append("D. Keep walking. Net saved 0 ticks.\nBest option letter:")
    request = {"model": args.model, "temperature": 0, "max_tokens": 1, "stream": False,
               "messages": [{"role": "system", "content": INSTRUCTION},
                            {"role": "user", "content": "\n".join(lines)}]}
    if observation:
        # No identities, solver scores or forecast outcomes reach this model.
        png, left, right = observation
        prompt = ("You are walking through a doorway. Blue people are coming toward you. "
                  "Orange people are going your way. Footstep intensity on your left %.2f and right %.2f. "
                  "Should you briefly slow down to give someone room? Answer Yes or No." % (left,right))
        image = "data:image/png;base64,"+base64.b64encode(png).decode("ascii")
        request["messages"] = [{"role":"user","content":[
            {"type":"image_url","image_url":{"url":image}}, {"type":"text","text":prompt}]}]
    headers = {"Content-Type": "application/json"}
    key = None if args.isolated_models else os.environ.get("OMLX_API_KEY")
    if key:
        headers["Authorization"] = "Bearer " + key
    # Direct loopback socket, no environment proxies or redirect following.
    client = http.client.HTTPConnection("127.0.0.1", args.port, timeout=45)
    try:
        client.request("POST", "/v1/chat/completions", compact(request), headers)
        reply = client.getresponse()
        if reply.status != 200:
            raise RuntimeError("oMLX HTTP error %d" % reply.status)
        body = reply.read(65537)
        if len(body) > 65536:
            raise ValueError("Oversize model reply")
        text = json.loads(body)["choices"][0]["message"]["content"]
        letter = text.strip().upper() if isinstance(text, str) else ""
        if observation:
            return {"YES":"A","NO":"D"}.get(letter)
        return letter if letter == "D" or letter in options else None
    finally:
        client.close()


def offers_at(row, previous, count):
    tick, offers = row["tick"], row["offers"]
    if (type(tick) is not int or not previous < tick <= 600
            or not isinstance(offers, list) or len(offers) > 3):
        raise ValueError("Invalid planning step")
    seen = set()
    for offer in offers:
        if not all(type(offer[k]) is int for k in ("actor", "other", "gain", "cost", "net", "hurt")):
            raise ValueError("Expected integer outcome")
        actor, other = offer["actor"], offer["other"]
        if (not 1 <= actor <= count or not 1 <= other <= count or actor == other
                or actor in seen or offer["net"] <= 0 or offer["gain"] < 3
                or not 0 <= offer["hurt"] <= count or not math.isfinite(offer["score"])):
            raise ValueError("Invalid or duplicate alternative")
        seen.add(actor)
    return tick, offers


def run(args, log):
    def record(event, **data):
        print(compact({"event": event, **data}), file=log, flush=True)

    recipe = {k: getattr(args, k) for k in FIELDS}
    record("start", version=1, recipe=recipe, model=args.model, port=args.port, vision=args.vision,
           hz=120, horizon=90, brake_ticks=24, temperature=0, max_tokens=1,
           objective="save_group_time_limit_delays_and_actor_cost")
    command = [args.engine, "--plan-view" if args.vision else "--plan", *recipe.values()]
    env = dict(os.environ)
    env.pop("OMLX_API_KEY", None)
    actions = []
    calls = valid = 0
    tick = -1
    rotations = {2: 0, 3: 0}
    engine = None
    try:
        engine = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  text=True, env=env)
        while True:
            line = engine.stdout.readline(300001)
            if not line:
                break
            if len(line) > 300000:
                raise ValueError("Oversize engine message")
            row = json.loads(line)
            tick, offers = offers_at(row, tick, int(args.count))
            # Rotate the options so a preference for the first letter does
            # not always select the top-ranked candidate from the engine.
            n = len(offers)
            if n > 1:
                start = rotations[n] % n
                offers = offers[start:] + offers[:start]
                rotations[n] += 1
            options = dict(zip("ABC", offers))
            selected, reason, choice = 0, "no_verified_yield", None
            if options:
                calls += 1
                record("request", tick=tick, options=options, D="keep_walking")
                observation = None
                if args.vision:
                    eye = row["eye"]
                    if n != 1 or eye["id"] != offers[0]["actor"]:
                        raise ValueError("Mismatched observer")
                    png, prefix = sensor_files(eye, tick, args.log)
                    observation = (png, eye["left"], eye["right"])
                    record("senses", tick=tick-1, actor=eye["id"], left=eye["left"],
                           right=eye["right"], view=prefix+".png", footsteps=prefix+".wav")
                choice = ask(options, args, observation)
                valid += choice is not None
                if choice in options:
                    selected = options[choice]["actor"]
                    reason = "model_selected_verified_gain"
                else:
                    reason = "model_declined" if choice == "D" else "invalid_reply_keep_walking"
            record("decision", tick=tick, actor=selected, choice=choice, reason=reason)
            actions.append(selected)
            print(selected, file=engine.stdin, flush=True)
        if engine.wait(timeout=5) != 0 or not actions:
            raise RuntimeError("Engine did not produce a complete plan")
        result = {"actions": actions, "model": args.model, "calls": calls, "valid": valid}
        record("complete", **result)
        return result
    except Exception as exc:
        # No server payloads, credentials or untrusted model prose in the log.
        record("failed", tick=tick, error=type(exc).__name__)
        raise
    finally:
        if engine is not None:
            if engine.poll() is None:
                engine.kill()
                engine.wait()
            engine.stdin.close()
            engine.stdout.close()


def timeout(signum, frame):
    if signum == signal.SIGTERM:
        raise InterruptedError("Local planning cancelled")
    # TimeoutError aliases socket.timeout on newer Python. A global deadline
    # must escape the connection retry loop even during server startup.
    raise RuntimeError("Local planning exceeded its time budget")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", required=True)
    parser.add_argument("--log", required=True)
    for field in FIELDS:
        parser.add_argument("--" + field, required=True)
    parser.add_argument("--port", type=int, default=8585)
    parser.add_argument("--model")
    parser.add_argument("--vision", action="store_true")
    parser.add_argument("--isolated-models", type=Path, metavar="PATH",
                        help="Start a temporary local oMLX server for a model folder up to 750 MiB")
    args = parser.parse_args()
    args.model = args.model or (VISION_MODEL if args.vision else MODEL)
    if not 1 <= args.port <= 65535:
        parser.error("Expected a valid local TCP port")
    try:
        with open(args.log, "x", encoding="utf-8") as log:
            # This helper runs as its own macOS process. Bound total time
            # including the engine handshake and all serial model requests.
            previous = signal.signal(signal.SIGALRM, timeout)
            terminate = signal.signal(signal.SIGTERM, timeout)
            # Reserve time for reaping a private server within the same limit.
            signal.alarm(120 - (SERVER_GRACE if args.isolated_models else 0))
            try:
                with local_server(args, log):
                    result = run(args, log)
            finally:
                signal.alarm(0)
                signal.signal(signal.SIGALRM, previous)
                signal.signal(signal.SIGTERM, terminate)
        print(compact(result))
    except Exception as exc:
        print("Local crowd planning failed (%s). Check the engine and oMLX on 127.0.0.1:%d."
              % (type(exc).__name__, args.port), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
