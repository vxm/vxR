"""Private Rocket-Next API session with a single, CPU-only text backend.

Run in a fresh interpreter. No shared Rocket-Next or Ollama service is contacted.
"""

import asyncio
from contextlib import contextmanager
import fcntl
from http.server import BaseHTTPRequestHandler, HTTPServer
import json
import os
from pathlib import Path
import resource
import secrets
import subprocess
import sys
import threading

from meeting import PEOPLE

MODEL = "Qwen2.5-0.5B-Instruct-4bit"
REPO = Path(__file__).resolve().parents[2]


def check_memory():
    if sys.platform == "darwin":
        pressure = subprocess.check_output(
            ["/usr/sbin/sysctl", "-n", "kern.memorystatus_vm_pressure_level"], timeout=3)
        if pressure.strip() != b"1":
            raise RuntimeError("macOS memory pressure above normal")
        if resource.getrusage(resource.RUSAGE_SELF).ru_maxrss > 640 * 1024**2:
            raise MemoryError("meeting process exceeded its 640 MiB high-water guard")


@contextmanager
def one_worker():
    # Lock the launcher code read-only. An abnormal exit also releases this lock.
    with open(__file__, "rb") as handle:
        try:
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as exc:
            raise RuntimeError("another meeting worker is already active") from exc
        yield


def roles(directory):
    root = directory / "seats"
    root.mkdir()
    rows = []
    for name, person in PEOPLE.items():
        profile = dict(id=name, full_name=name, working_style="Speak plainly.")
        rows.append(dict(id=name, name=person.role, watches=[], profile=profile))
        dossier = root / "dossiers" / name
        dossier.mkdir(parents=True)
        (dossier / "prompt.md").write_text(f"You are {name}, the {person.role}.\n")
    (root / "mission_control_roles.json").write_text(json.dumps({"human_roles": rows}))
    (root / "routing.json").write_text("{}")
    return root


def public_line(text):
    """One utterance of plain dialogue, never a control token or speaker switch."""
    if not isinstance(text, str) or "\n" in text or "\r" in text:
        raise ValueError("invalid meeting speech")
    text = " ".join(text.split())
    if (len(text) > 512 or "<" in text or ">" in text or "\ufffd" in text
            or not text.isprintable()):
        raise ValueError("invalid meeting speech")
    return text or "Pass"


def infer(model, prompt, options):
    if options is None:
        from cpu_choice import generate
        line, diagnostic = generate(model, prompt, guard=check_memory)
        # Silence is a legitimate outcome. Nothing is substituted for a speaker's argument.
        return {"args": {"action": "utterance"}, "say": public_line(line)}, diagnostic
    from cpu_choice import rank
    margins = {}
    best, forward, reverse = rank(model, prompt, list(options.values()),
                                  diagnostics=margins, guard=check_memory)
    keys = list(options)
    return ({"args": {"action": keys[best]}, "say": options[keys[best]]},
            dict(forward=keys[forward], reverse=keys[reverse], **margins))


class ChoiceHandler(BaseHTTPRequestHandler):
    """Ollama-compatible subset for this one meeting, one pending request at a time."""
    timeout = 5

    def log_message(self, *_):
        pass

    def send_json(self, obj):
        data = json.dumps(obj).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path != "/api/tags":
            return self.send_error(404)
        self.send_json({"models": [{"name": MODEL}]})

    def do_POST(self):
        if self.path != "/api/chat" or self.server.pending is None:
            return self.send_error(404)
        try:
            size = int(self.headers.get("Content-Length", "0"))
            if not 0 < size < 16384:
                return self.send_error(400)
            body = json.loads(self.rfile.read(size))
            prompt = body["messages"][0]["content"]
            name, expected = self.server.pending
            if (body["model"] != MODEL or not prompt.endswith(expected + "\nJSON:")
                    or not prompt.startswith(f"You are {name}, {PEOPLE[name].role}.")):
                return self.send_error(403)
        except (ValueError, KeyError, IndexError, TypeError, AttributeError):
            return self.send_error(400)
        self.server.pending = None
        # Remove the API's JSON instructions and nonce. Preserve the role and evidence.
        role = prompt.splitlines()[0].split("Read-only mission analysis")[0].strip()
        local, menu = expected.split("\n", 1)[1].rsplit("\nAllowed actions: ", 1)
        options = json.loads(menu)
        try:
            answer, self.server.diagnostic = infer(self.server.model, role + "\n" + local, options)
        except Exception as error:
            self.server.failure = error
            return self.send_error(500)
        self.server.answer = answer
        self.send_json({"message": {"content": json.dumps(answer)}, "done": True})


def validate(reply, request, speaker, options):
    if (reply.get("request_id") != request or reply.get("agent_id") != speaker
            or reply.get("model") != MODEL or reply.get("call") != "info"
            or reply.get("command") != "" or reply.get("recommendation") != ""):
        raise ValueError("unexpected Rocket-Next reply")
    args = reply.get("args")
    action = args.get("action") if isinstance(args, dict) else None
    if options is None:
        if action != "utterance" or not reply.get("say"):
            raise ValueError("missing Rocket-Next utterance")
        return public_line(reply["say"])
    if not isinstance(action, str) or action not in options or options[action] != reply.get("say"):
        raise ValueError("invalid spoken choice")
    return action


@contextmanager
def session(directory, checkout):
    """ASGI runs the real FastAPI routes and middleware without publishing a port."""
    check_memory()
    if not (checkout / "rocket_next/server.py").is_file():
        raise FileNotFoundError(f"Missing Rocket-Next checkout in {checkout}")
    with one_worker(), HTTPServer(("127.0.0.1", 0), ChoiceHandler) as backend:
        from cpu_choice import load_model
        import httpx
        root = roles(directory)
        backend.model = load_model(REPO / "editor/build/omlx-models" / MODEL)
        backend.pending = None
        os.environ.update(AGENTS_ROOT=str(root), OLLAMA_MODEL=MODEL,
                          OLLAMA_HOST=f"http://127.0.0.1:{backend.server_port}",
                          NO_PROXY="*", no_proxy="*", HF_HUB_OFFLINE="1")
        sys.path.insert(0, str(checkout))
        from rocket_next import request_log
        request_log.LOG_FILE = directory / "api.jsonl"
        from rocket_next.server import app

        async def api(path, payload):
            async with httpx.AsyncClient(transport=httpx.ASGITransport(app=app),
                                         base_url="http://127.0.0.1", trust_env=False) as client:
                response = (await client.post(path, json=payload) if payload else await client.get(path))
                response.raise_for_status()
                return response.json()

        def decide(request, speaker, phase, known, observation, options):
            check_memory()
            # Authenticate even the private loopback hop. No nonce enters the model.
            text = (secrets.token_hex(16) + "\n" + observation
                    + "\nAllowed actions: " + json.dumps(options))
            backend.pending = speaker, text
            backend.answer = backend.diagnostic = backend.failure = None
            body = dict(request_id=request, text=text, model=MODEL, think=True,
                        route=dict(agent_id=speaker, mode="mission_review"))
            try:
                reply = asyncio.run(api("/next", body))
            except Exception:
                if backend.failure is not None:
                    raise backend.failure from None
                raise
            check_memory()
            action = validate(reply, request, speaker, options)
            if (backend.pending is not None or not backend.diagnostic
                    or not backend.answer or reply.get("say") != backend.answer["say"]):
                raise ValueError("unverified model backend")
            return action, dict(model=MODEL, **backend.diagnostic)

        thread = threading.Thread(target=backend.serve_forever, daemon=True)
        thread.start()
        try:
            info = asyncio.run(api("/health", None))
            if (info.get("agents_root") != str(root) or info.get("agents_error")
                    or info.get("model") != MODEL or not info.get("model_present")
                    or not info.get("ollama_ok") or info.get("busy") is not False):
                raise RuntimeError("private Rocket-Next service unavailable")
            roster = asyncio.run(api("/agents", None))
            if {a["id"] for a in roster["agents"]} != set(PEOPLE):
                raise RuntimeError("unexpected Rocket-Next seats")
            yield decide
        finally:
            backend.shutdown()
            thread.join()
