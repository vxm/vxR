"""Contract tests for omlx_crowd. No live model or network needed."""

import base64
import contextlib
import io
import json
import os
import signal
import subprocess
import tempfile
import unittest
import wave
from pathlib import Path
from unittest.mock import Mock, call, patch

import omlx_crowd as planner


ONE = dict(actor=6, other=8, gain=11, cost=3, net=8, hurt=1, score=.61)
TWO = dict(actor=4, other=2, gain=7, cost=-2, net=10, hurt=0, score=.7)


class PlannerTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.log = Path(tmp.name) / "actions.jsonl"
        self.recipe = ["64", "0.14", "1.40", "0.9", "271828", "1"]
        self.argv = ["omlx_crowd.py", "--engine", "engine", "--log", str(self.log)]
        for field, value in zip(planner.FIELDS, self.recipe):
            self.argv.extend(["--" + field, value])
        self.engine = Mock()
        self.engine.poll.return_value = self.engine.wait.return_value = 0
        self.client = Mock()
        self.reply = self.client.getresponse.return_value
        self.reply.status = 200

    def simulate(self, rows, letters=()):
        self.engine.stdout = io.StringIO("".join(
            json.dumps(offers if isinstance(offers, dict)
                       else {"tick": i*30+1, "offers": offers}) + "\n"
            for i, offers in enumerate(rows)))
        self.reply.read.side_effect = [
            json.dumps({"choices": [{"message": {"content": letter}}]}).encode()
            for letter in letters]
        self.output, self.error = io.StringIO(), io.StringIO()
        local = "--isolated-models" in self.argv
        with patch("sys.argv", self.argv), patch.dict(os.environ, OMLX_API_KEY="sample-key"), \
                patch("subprocess.Popen", side_effect=[self.server, self.engine] if local
                      else [self.engine]) as self.launch, \
                patch("http.client.HTTPConnection", side_effect=[self.status, self.client] if local
                      else [self.client] * len(rows)) as self.connect, \
                contextlib.redirect_stdout(self.output), contextlib.redirect_stderr(self.error):
            return planner.main()

    def test_decisions(self):
        self.assertEqual(self.simulate([[], [ONE, TWO], [ONE, TWO], [ONE], [TWO], [ONE]],
                                       [" A", "a", "D", "B", "unexpected prose"]), 0)
        result = json.loads(self.output.getvalue())
        self.assertEqual(result, {"model": planner.MODEL, "calls": 5, "valid": 3,
                                  "actions": [0, 6, 4, 0, 0, 0]})
        self.assertEqual(self.launch.call_args.args[0], ["engine", "--plan", *self.recipe])
        self.assertNotIn("OMLX_API_KEY", self.launch.call_args.kwargs["env"])
        self.assertEqual("".join(c.args[0] for c in self.engine.stdin.write.call_args_list),
                         "0\n6\n4\n0\n0\n0\n")
        self.assertEqual(self.connect.call_args_list, [call("127.0.0.1", 8585, timeout=45)] * 5)
        method, path, data, headers = self.client.request.call_args.args
        self.assertEqual((method, path), ("POST", "/v1/chat/completions"))
        self.assertEqual(headers["Authorization"], "Bearer sample-key")
        self.assertEqual(json.loads(data)["max_tokens"], 1)
        raw = self.log.read_text()
        self.assertNotIn("sample-key", raw)
        self.assertNotIn("unexpected prose", raw)
        events = [json.loads(line) for line in raw.splitlines()]
        self.assertEqual(events[0]["recipe"]["seed"], "271828")
        self.assertEqual(events[4]["options"]["A"], TWO)
        self.assertEqual(events[-2]["reason"], "invalid_reply_keep_walking")
        self.assertEqual(events[-1]["actions"], result["actions"])

    def test_no_candidates(self):
        self.assertEqual(self.simulate([[], []]), 0)
        self.connect.assert_not_called()
        self.assertEqual(json.loads(self.output.getvalue())["valid"], 0)

    def test_existing_log_protected(self):
        self.log.write_text("previous session")
        self.assertNotEqual(self.simulate([[]]), 0)
        self.assertEqual(self.log.read_text(), "previous session")
        self.launch.assert_not_called()

    def isolated(self):
        self.folder = self.log.parent / "models"
        self.folder.mkdir()
        (self.folder / "model.safetensors").write_bytes(b"stub")
        self.argv.extend(["--isolated-models", str(self.folder)])
        self.server = Mock(returncode=0)
        self.server.poll.side_effect = [None, None, 0]
        self.status = Mock()
        reply = self.status.getresponse.return_value
        reply.status = 200
        reply.read.return_value = json.dumps({"data": [{"id": planner.MODEL}]}).encode()
        sock = patch("socket.socket")
        self.sock = sock.start().return_value.__enter__.return_value
        self.sock.getsockname.return_value = ("127.0.0.1", 49181)
        self.addCleanup(sock.stop)

    def test_private_server_and_cleanup(self):
        self.isolated()
        self.assertEqual(self.simulate([[ONE]], ["A"]), 0)
        self.sock.bind.assert_called_once_with(("127.0.0.1", 0))
        self.status.request.assert_called_once_with("GET", "/v1/models")
        self.assertEqual(self.connect.call_args_list,
                         [call("127.0.0.1", 49181, timeout=t) for t in (2, 45)])
        server = self.launch.call_args_list[0]
        base = server.kwargs["cwd"]
        self.assertEqual(server.args[0], [planner.OMLX_CLI, "serve", "--host", "127.0.0.1",
                         "--port", "49181", "--base-path", base, "--model-dir",
                         str(self.folder.resolve()), "--max-concurrent-requests", "1",
                         "--memory-guard", "safe", "--no-cache"])
        self.assertFalse(Path(base).exists())
        env = server.kwargs["env"]
        self.assertEqual(env["HOME"], base)
        self.assertNotIn("OMLX_API_KEY", env)
        for key in ("HF_HUB_OFFLINE", "TRANSFORMERS_OFFLINE", "OMP_NUM_THREADS",
                    "OPENBLAS_NUM_THREADS", "VECLIB_MAXIMUM_THREADS"):
            self.assertEqual(env[key], "1")
        self.assertNotIn("Authorization", self.client.request.call_args.args[3])
        self.server.terminate.assert_called_once()
        self.server.kill.assert_not_called()
        self.assertNotIn("sample-key", self.log.read_text())

    def test_private_server_rejects_excessive_combined_size(self):
        self.isolated()
        with patch.object(planner, "MAX_WEIGHTS", 6):
            (self.folder / "second.safetensors").write_bytes(b"stub")
            self.assertNotEqual(self.simulate([]), 0)
        self.launch.assert_not_called()
        self.connect.assert_not_called()

    def test_timeout_during_startup(self):
        self.isolated()
        self.server.poll.side_effect = [None, None, None]
        self.server.wait.side_effect = [subprocess.TimeoutExpired("test", 5), 0]
        self.status.request.side_effect = lambda *_: planner.timeout(signal.SIGALRM, None)
        self.assertNotEqual(self.simulate([]), 0)
        self.server.terminate.assert_called_once()
        self.server.kill.assert_called_once()
        self.assertEqual(self.launch.call_count, 1)
        self.assertFalse(Path(self.launch.call_args.kwargs["cwd"]).exists())

    def test_sigterm_during_inference(self):
        self.isolated()
        self.engine.poll.return_value = None
        self.client.request.side_effect = lambda *_: signal.raise_signal(signal.SIGTERM)
        self.assertNotEqual(self.simulate([[ONE]]), 0)
        self.engine.kill.assert_called_once()
        self.server.terminate.assert_called_once()
        self.assertEqual(self.output.getvalue(), "")
        self.assertIn('"event":"failed"', self.log.read_text())

    def test_vision_observation(self):
        self.argv.append("--vision")
        eye = {"id": 6, "width": 224, "height": 140, "left": 0.17, "right": 0.31,
               "rgb": "ab" * (224 * 140 * 3), "pcm": "01" * 33600}
        row = {"tick": 31, "offers": [ONE], "eye": eye}
        self.assertEqual(self.simulate([row], [" Yes"]), 0)
        self.assertEqual(json.loads(self.output.getvalue())["actions"], [6])
        self.assertEqual(self.launch.call_args.args[0], ["engine", "--plan-view", *self.recipe])
        data = json.loads(self.client.request.call_args.args[2])
        self.assertEqual(data["model"], planner.VISION_MODEL)
        self.assertEqual(len(data["messages"]), 1)
        image, text = data["messages"][0]["content"]
        self.assertIn("left 0.17 and right 0.31", text["text"])
        for phrase in ("Net saved", "Person 6", "score"):
            self.assertNotIn(phrase, text["text"])
        prefix, payload = image["image_url"]["url"].split(",")
        self.assertEqual(prefix, "data:image/png;base64")
        png = (self.log.parent / "actions-t30-agent6.png").read_bytes()
        self.assertEqual(base64.b64decode(payload), png)
        self.assertTrue(png.startswith(b"\x89PNG\r\n\x1a\n"))
        with wave.open(str(self.log.parent / "actions-t30-agent6.wav"), "rb") as wav:
            self.assertEqual(wav.getparams()[:4], (2, 2, 24000, 8400))
            self.assertEqual(wav.readframes(8400), bytes.fromhex(eye["pcm"]))
        self.assertNotIn(payload, self.log.read_text())

    def test_vision_wrong_agent(self):
        self.argv.append("--vision")
        row = {"tick": 31, "offers": [ONE], "eye": {"id": 7}}
        self.assertNotEqual(self.simulate([row]), 0)
        self.connect.assert_not_called()

    def test_reject_unverified_or_duplicate(self):
        for offers in ([dict(ONE, gain=1)], [ONE, ONE], [dict(ONE, net=0)], [dict(ONE, actor=8)]):
            with self.assertRaises(ValueError):
                planner.offers_at(dict(tick=1, offers=offers), 0, 64)

    def test_refuse_redirect_and_close_engine(self):
        self.reply.status = 302
        self.engine.poll.return_value = None
        self.assertNotEqual(self.simulate([[ONE]]), 0)
        self.assertEqual(self.output.getvalue(), "")
        self.assertEqual(self.connect.call_count, 1)
        self.engine.kill.assert_called_once()
        self.assertIn('"event":"failed"', self.log.read_text())

    def test_engine_error_rejects_partial_plan(self):
        self.engine.wait.return_value = 1
        self.assertNotEqual(self.simulate([[]]), 0)
        self.assertEqual(self.output.getvalue(), "")


if __name__ == "__main__":
    unittest.main()
