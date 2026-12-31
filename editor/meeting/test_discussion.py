"""Offline tests for conversation, controls and replay. No model or server required."""

from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from discussion import BALLOT, BRIEF, NOTES, observation, run_discussion
from meeting import PEOPLE
from replay import write_replay
from rocket import MODEL, public_line, validate


def sample(request, seat, phase, known, prompt, options):
    if phase == "speak":
        assert options is None
        line = {"Mara": "What about the seats?", "Ivo": "There are chairs.",
                "Bea": "Pass.", "Nico": "Can they hear over that drilling?"}[seat]
        return line, dict(model=MODEL, generated_tokens=7, stop="sentence")
    assert options == BALLOT
    result = "Atrium" if "drilling?" in prompt else "Garden"
    return result, dict(model=MODEL, forward=result, reverse="Garden")


class DiscussionTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.path = Path(temporary.name)

    def simulate(self, decide=sample):
        with redirect_stdout(io.StringIO()):
            events = run_discussion(self.path, decide)
        self.assertEqual(events, self.rows())
        return events

    def rows(self):
        return list(map(json.loads, (self.path / "discussion.jsonl").read_text().splitlines()))

    def test_turns_receive_only_earlier_local_speech(self):
        events = self.simulate()
        turns = {t["turn"]: t for t in events if t["event"] == "turn"}
        for t in turns.values():
            self.assertNotIn("My vote", t["observation"])
            self.assertNotIn('"Pass."', t["observation"])
            for prev in t["context_turns"]:
                self.assertLess(prev, t["turn"])
                self.assertEqual(turns[prev]["action"], "speak")
                self.assertNotEqual(t["omitted"], turns[prev]["speaker"])
                if t["phase"] == "self":
                    self.assertEqual(turns[prev]["speaker"], t["speaker"])
            if t["phase"] == "vote":
                self.assertFalse(t["context_turns"])
            if t["phase"] != "speak" or t["action"] == "pass":
                self.assertFalse(t["heard"])
        self.assertEqual(sum(t["phase"] == "speak" for t in turns.values()), 8)
        self.assertEqual(len(turns), len({t["request_id"] for t in turns.values()}))
        self.assertEqual([e["request_id"] for e in events if e["event"] == "request"],
                         [t["request_id"] for t in turns.values()])

    def test_fact_check_changes_only_discussion_after_opening(self):
        self.assertEqual(set(NOTES), set(PEOPLE))
        self.assertEqual(observation("Mara", "speak", [], 1, False),
                         observation("Mara", "speak", [], 1, True))
        context = [dict(speaker="Mara", say="What works best?")]
        for seat in PEOPLE:
            self.assertIn(NOTES[seat], BRIEF)
            prompt = observation(seat, "speak", context, 2 if seat == "Mara" else 1, True)
            self.assertEqual(prompt.splitlines()[-2], NOTES[seat])
            for phase in ("vote", "revote", "self", "omit"):
                self.assertEqual(observation(seat, phase, context, 0, False),
                                 observation(seat, phase, context, 0, True))

    def test_sensitivity_is_measured_without_changing_the_ballots(self):
        end = self.simulate()[-1]
        self.assertEqual(end["first_decision"], "Garden")
        self.assertEqual(end["decision"], "Atrium")
        self.assertEqual(end["self_votes"]["Nico"], "Atrium")
        self.assertEqual(end["self_votes"]["Mara"], "Garden")
        self.assertEqual(end["omissions"]["Mara"]["Nico"], "Garden")
        self.assertEqual(end["omissions"]["Mara"]["Ivo"], "Atrium")
        self.assertNotIn("Bea", end["omissions"]["Mara"])  # passed
        self.assertNotIn("Nico", end["omissions"]["Nico"])

    def test_unheard_lines_do_not_reach_listener(self):
        with patch("discussion.reception", side_effect=lambda a,b,_: -1 if b == "Mara" else 12):
            events = self.simulate()
        for t in events:
            if t.get("speaker") == "Mara":
                self.assertNotIn("drilling?", t["observation"])
        self.assertEqual(events[-1]["votes"]["Mara"], "Garden")
        self.assertNotIn("Mara", events[-1]["omissions"])

    def test_no_objections_or_changes_are_injected(self):
        def silent(request, seat, phase, known, prompt, options):
            return ("Pass" if phase == "speak" else "Garden"), {}
        events = self.simulate(silent)
        self.assertFalse(any(t.get("action") == "speak" for t in events))
        self.assertEqual(events[-1]["omissions"], {})
        self.assertEqual(events[-1]["outcome"], "Hold")
        self.assertEqual(set(events[-1]["votes"]), set(PEOPLE))
        with self.assertRaises(FileExistsError):
            self.simulate()

    def test_partial_run_preserves_request(self):
        def fail(*_):
            raise MemoryError("large debug body")
        with self.assertRaises(MemoryError):
            self.simulate(fail)
        rows = self.rows()
        self.assertEqual([r["event"] for r in rows], ["start","request","abort"])
        self.assertEqual(rows[-2]["turn"], rows[-1]["turn"])
        self.assertNotIn("large debug body", str(rows))
        with self.assertRaises(ValueError):
            write_replay(self.path / "incomplete.html", [rows])

    def test_rocket_reply_guards(self):
        reply = dict(request_id="id", agent_id="Nico", call="info", model=MODEL,
                     command="", recommendation="", args={"action":"utterance"}, say="Can they hear?")
        self.assertEqual(validate(reply, "id", "Nico", None), "Can they hear?")
        for patch_fields in (dict(args={"action":"vote"}), dict(say="x\nNico: y"),
                             dict(command="something"), dict(say="<|im_start|>"),
                             dict(say="a"*513), dict(say=""), dict(say={"not":"speech"})):
            with self.assertRaises(ValueError):
                validate({**reply, **patch_fields}, "id", "Nico", None)
        self.assertEqual(public_line(""), "Pass")

    def test_replay_treats_transcript_as_data(self):
        rows = self.simulate()
        rows[2]["say"] = "</script><script>alert(3)</script>"
        viewer = self.path / "transcript.html"
        write_replay(viewer, [rows])
        self.assertNotIn(rows[2]["say"], viewer.read_text())
        with self.assertRaises(ValueError):
            write_replay(viewer, [rows, rows])


if __name__ == "__main__":
    unittest.main()
