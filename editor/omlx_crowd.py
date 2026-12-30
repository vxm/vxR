"""Ask a local oMLX model to choose among independently simulated yields.

The solver supplies the only allowed actions. The model may decline. Replay
uses the recorded IDs and never needs a running model.
"""

import argparse
import base64
import http.client
import json
import math
import os
import signal
import subprocess
import sys
import struct
import wave
import zlib
from pathlib import Path


FIELDS = ("count", "radius", "speed", "gap", "seed", "opposing")
MODEL = "Qwen2.5-0.5B-Instruct-4bit"
VISION_MODEL = "SmolVLM-500M-Instruct-4bit"
INSTRUCTION = (
    "Choose one action at a doorway. Save time for the group. Prefer higher net "
    "time saved, fewer delayed people and lower cost to the person yielding. "
    "The simulation compares the next 90 ticks against no yield. Net counts "
    "time saved across all people. A negative cost means a saving. "
    "Reply with exactly one option letter."
)


def compact(value):
    return json.dumps(value, separators=(",", ":"), allow_nan=False)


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
    key = os.environ.get("OMLX_API_KEY")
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
    raise TimeoutError("Local planning exceeded its time budget")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", required=True)
    parser.add_argument("--log", required=True)
    for field in FIELDS:
        parser.add_argument("--" + field, required=True)
    parser.add_argument("--port", type=int, default=8585)
    parser.add_argument("--model")
    parser.add_argument("--vision", action="store_true")
    args = parser.parse_args()
    args.model = args.model or (VISION_MODEL if args.vision else MODEL)
    if not 1 <= args.port <= 65535:
        parser.error("Expected a valid local TCP port")
    try:
        with open(args.log, "x", encoding="utf-8") as log:
            # This helper runs as its own macOS process. Bound total time
            # including the engine handshake and all serial model requests.
            previous = signal.signal(signal.SIGALRM, timeout)
            signal.alarm(120)
            try:
                result = run(args, log)
            finally:
                signal.alarm(0)
                signal.signal(signal.SIGALRM, previous)
        print(compact(result))
    except Exception as exc:
        print("Local crowd planning failed (%s). Check the engine and oMLX on 127.0.0.1:%d."
              % (type(exc).__name__, args.port), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
