"""Contract tests for omlx_crowd. No live model or network needed."""

import contextlib
import io
import json
import os
import tempfile
import unittest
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
            json.dumps({"tick": i*30+1, "offers": offers}) + "\n"
            for i, offers in enumerate(rows)))
        self.reply.read.side_effect = [
            json.dumps({"choices": [{"message": {"content": letter}}]}).encode()
            for letter in letters]
        self.output, self.error = io.StringIO(), io.StringIO()
        with patch("sys.argv", self.argv), patch.dict(os.environ, OMLX_API_KEY="sample-key"), \
                patch("subprocess.Popen", return_value=self.engine) as self.launch, \
                patch("http.client.HTTPConnection", return_value=self.client) as self.connect, \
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
