"""Run with python3 -B editor/meeting/test_meeting.py. No weights or network needed."""

import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from meeting import CHECK, FACTS, PEOPLE, THRESHOLD_DB, rules, run
from replay import write_replay
from rocket import MODEL, check_memory, one_worker, roles, validate


class MeetingTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.directory = Path(folder.name)

    def simulate(self, case="masked", policy=rules):
        result = run(self.directory, case, "test", policy)
        with (self.directory / f"{case}.jsonl").open() as log:
            self.assertEqual(result, list(map(json.loads, log)))
        return result

    def test_single_missed_line_and_local_repair(self):
        quiet, masked = self.simulate("quiet"), self.simulate()
        self.assertEqual(quiet[0]["knowledge"], masked[0]["knowledge"])
        self.assertTrue(all(len(v) == 1 for v in quiet[0]["knowledge"].values()))
        self.assertEqual(quiet[4]["missed"], [])
        self.assertGreater(quiet[4]["levels"]["Mara"], THRESHOLD_DB)
        self.assertEqual(masked[4]["missed"], ["Mara"])
        self.assertLess(masked[4]["levels"]["Mara"], THRESHOLD_DB)
        self.assertEqual(quiet[5]["action"], "proceed")
        self.assertEqual(masked[5]["action"], "repeat")
        self.assertNotIn("drilling", masked[5]["observation"])
        self.assertNotIn("garden_noise", masked[5]["knowledge"]["Mara"])
        self.assertEqual(masked[6]["say"], masked[4]["say"])
        self.assertIn("garden_noise", masked[6]["knowledge"]["Mara"])
        self.assertEqual(masked[-1], quiet[-1])
        self.assertEqual(masked[-1]["outcome"], "Atrium")

    def test_skip_repair_does_not_leak_missing_fact_or_private_ballots(self):
        def skip(request, speaker, phase, known, observation, options):
            if phase == "check":
                return "proceed", {}
            self.assertEqual("drilling" in observation, speaker != "Mara")
            self.assertNotIn("My vote", observation)
            return rules(request, speaker, phase, known, observation, options)

        events = self.simulate(policy=skip)
        self.assertEqual(events[-1]["known_pairs"], 15)
        self.assertEqual(events[-1]["votes"]["Mara"], "Garden")
        self.assertEqual(events[-1]["decision"], "Atrium")
        for row in events[6:-1]:
            self.assertEqual((row["heard"], row["missed"], row["levels"]), ([], [], {}))

    def test_reconsideration_preserves_votes_and_blocks_wrong_majority(self):
        def stubborn(request, speaker, phase, known, observation, options):
            if phase == "check":
                return "proceed", {}
            if phase == "revote":
                self.assertIn("ten chairs to spare", observation)
                if speaker == "Bea":
                    return "Atrium", {}
            return "Garden", {}

        events = self.simulate(policy=stubborn)
        self.assertEqual([e["speaker"] for e in events if e.get("phase") == "challenge"],
                         ["Nico", "Bea"])
        end = events[-1]
        self.assertEqual(end["first_votes"]["Bea"], "Garden")
        self.assertEqual(end["votes"]["Bea"], "Atrium")
        self.assertEqual((end["decision"], end["outcome"]), ("Garden", "Hold"))

    def test_tie_cannot_approve_booking(self):
        def split(request, speaker, phase, known, observation, options):
            if phase == "check":
                return "proceed", {}
            return ("Garden" if speaker in ("Ivo", "Bea") else "Atrium"), {}
        end = self.simulate(policy=split)[-1]
        self.assertEqual((end["decision"], end["outcome"]), ("Wait", "Hold"))

    def test_failure_is_logged_and_cannot_overwrite(self):
        with self.assertRaises(ValueError):
            self.simulate(policy=lambda *_: ("invalid", {}))
        rows = (self.directory / "masked.jsonl").read_text().splitlines()
        self.assertEqual(json.loads(rows[-1])["event"], "abort")
        with self.assertRaises(FileExistsError):
            self.simulate()
        with self.assertRaises(ValueError):
            write_replay(self.directory / "viewer.html", [list(map(json.loads, rows))])

    def test_replay_inert_data(self):
        events = self.simulate()
        events[1]["say"] = "</script><script>alert(1)</script>"
        path = self.directory / "replay.html"
        write_replay(path, [events])
        self.assertNotIn(events[1]["say"], path.read_text())

    def test_private_roles(self):
        root = roles(self.directory)
        seats = json.loads((root / "mission_control_roles.json").read_text())["human_roles"]
        self.assertEqual(set(PEOPLE), {p["id"] for p in seats})
        for p in seats:
            self.assertEqual(p["watches"], [])
            self.assertFalse(any(fact in str(p) for fact in FACTS.values()))

    def test_api_requires_current_seat_matching_line_and_no_commands(self):
        reply = dict(request_id="one", agent_id="Mara", call="info", model=MODEL,
                     command="", recommendation="", args={"action": "repeat"}, say=CHECK["repeat"])
        self.assertEqual(validate(reply, "one", "Mara", CHECK), "repeat")
        for attr, value in [("request_id", "two"), ("agent_id", "Nico"), ("command", "go"),
                            ("model", "other"), ("say", CHECK["proceed"]), ("args", None),
                            ("args", {"action": "invented"})]:
            with self.subTest(key=attr), self.assertRaises(ValueError):
                validate({**reply, attr: value}, "one", "Mara", CHECK)

    def test_one_worker(self):
        # Exercise flock on a private inode. An active experiment must never block
        # the offline test suite or have its own lock taken by a unit test.
        lock = self.directory / "test.lock"
        lock.touch()
        with patch("rocket.__file__", str(lock)):
            with one_worker():
                with self.assertRaises(RuntimeError), one_worker():
                    pass
            with one_worker():
                pass

    @patch("rocket.sys.platform", "darwin")
    @patch("rocket.subprocess.check_output")
    def test_pressure_guard(self, pressure):
        pressure.return_value = b"2\n"
        with self.assertRaises(RuntimeError):
            check_memory()
        pressure.return_value = b"1\n"
        with patch("rocket.resource.getrusage") as usage:
            usage.return_value.ru_maxrss = 641 << 20
            with self.assertRaises(MemoryError):
                check_memory()


if __name__ == "__main__":
    unittest.main()
