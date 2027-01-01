"""Offline tests for private records, lost messages and fixed-transcript interventions."""

from contextlib import redirect_stdout
from dataclasses import replace
import io
import json
from pathlib import Path
import tempfile
import unittest

from belief_meeting import prompt_for, run_beliefs
from beliefs import (SOURCES, Source, initial_records, probability, share, snapshot,
                     without)
from meeting import PEOPLE
from replay import write_replay


def scripted_probe(request, name, phase, known, observation, options):
    if options is None:
        # A claim a speaker could make without holding the corresponding document.
        line = "I read the drilling notice." if name == "Nico" else "There are 200 seats."
        return line, {"stop": "sentence"}
    # Deliberately disagree with the rule, making leakage or vote replacement visible.
    return "Garden", {"forward": "Garden", "reverse": "Atrium"}


class EvidenceTests(unittest.TestCase):
    def test_independence_duplicates_and_conflict(self):
        fact = "garden_quiet"
        self.assertEqual(probability(fact, []), 0.5)
        p = probability(fact, ["walk"])
        self.assertAlmostEqual(p, 0.8)
        self.assertEqual(probability(fact, ["walk"] * 100), p)
        sources = dict(SOURCES, other=replace(SOURCES["walk"], label="Second inspection"))
        self.assertAlmostEqual(probability(fact, ["walk", "other"], sources), 16 / 17)
        sources["other"] = replace(sources["other"], supports=False)
        self.assertEqual(probability(fact, ["walk", "other"], sources), 0.5)
        self.assertAlmostEqual(probability(fact, ["walk", "notice"]), 4 / 53)
        self.assertEqual(probability(fact, ["walk", "notice"]),
                         probability(fact, ["notice", "walk", "notice"]))

    def test_invalid_ratings_or_sources_fail(self):
        for bad in [float("nan"), float("inf"), -1, 0.49, 1, 2]:
            with self.assertRaises(ValueError):
                Source("Bad", "guests", True, bad)
        with self.assertRaises(ValueError):
            Source("Bad", "unknown", False, 0.9)
        with self.assertRaises(KeyError):
            probability("guests", ["made_up"])
        with self.assertRaises(ValueError):
            share(initial_records(), "Mara", ["notice"], ["Ivo"])

    def test_notice_threshold(self):
        for rating, expected in [(0.57, "Garden"), (4 / 7, "Garden"), (0.58, "Atrium")]:
            sources = dict(SOURCES, notice=replace(SOURCES["notice"], reliability=rating))
            state = snapshot({"Mara": tuple(sources)}, sources)["Mara"]
            self.assertEqual(state["recommendation"], expected)

    def test_late_delivery_counts_same_origin_once(self):
        records = initial_records()
        opening = snapshot(records)
        after, changes = share(records, "Nico", ["notice"], ["Ivo", "Bea"])
        self.assertEqual(snapshot(after)["Mara"], opening["Mara"])
        self.assertEqual(changes[0]["status"], "missed")
        relayed, changes = share(after, "Bea", ["notice"], ["Mara", "Ivo", "Nico"])
        self.assertEqual([c["status"] for c in changes], ["added", "duplicate", "duplicate"])
        self.assertEqual(snapshot(after)["Ivo"], snapshot(relayed)["Ivo"])
        self.assertEqual(snapshot(records), opening)
        self.assertNotIn("notice", after["Mara"])
        dropped = without(relayed, "notice")
        for name in PEOPLE:
            self.assertIn("notice", relayed[name])
            self.assertNotIn("notice", dropped[name])
            self.assertAlmostEqual(probability("garden_quiet", dropped[name]), 0.80)

    def test_likely_first_changes_polarity_only(self):
        states = snapshot(initial_records())
        for name in ("Mara", "Ivo", "Bea"):
            self.assertEqual(prompt_for(states[name], []),
                             prompt_for(states[name], [], likely_first=True))
        original = prompt_for(states["Nico"], [])
        alternate = prompt_for(states["Nico"], [], likely_first=True)
        self.assertIn("quiet during the reading: 7.5%", original)
        self.assertIn("Drilling notice against 98%", original)
        self.assertIn("noisy during the reading: 92.5%", alternate)
        self.assertIn("Drilling notice for 98%", alternate)
        self.assertIn("walkthrough against 80%", alternate)
        self.assertEqual(states, snapshot(initial_records()))


class MeetingTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name)
        with redirect_stdout(io.StringIO()):
            self.events = run_beliefs(self.path, scripted_probe)
        self.speech = [r for r in self.events if r["event"] == "speech"]
        self.end = self.events[-1]

    def request(self, name, stage):
        return next(r for r in self.events if r.get("event") == "request"
                    and r["speaker"] == name and r["stage"] == stage)

    def test_local_inputs_and_no_privileged_information(self):
        self.assertNotIn("Drilling", self.request("Mara", "initial")["observation"])
        self.assertIn("Drilling", self.request("Nico", "initial")["observation"])
        self.assertNotIn("drilling", self.request("Mara", "round1")["observation"].lower())
        self.assertNotIn(4, self.request("Mara", "final")["context_turns"])
        self.assertIn(4, self.request("Bea", "round1")["context_turns"])
        self.assertIn("notice", self.request("Mara", "final")["state"]["sources"])
        self.assertEqual(self.speech[3]["missed"], ["Mara"])
        self.assertEqual(self.speech[6]["cards"], ["notice"])
        self.assertNotIn("200 seats", str(self.speech[-1]["states"]))
        self.assertEqual(self.request("Ivo", "initial")["state"],
                         self.request("Ivo", "initial_with_chat")["state"])
        self.assertEqual(self.request("Ivo", "final")["context_turns"],
                         self.request("Ivo", "initial_with_chat")["context_turns"])

    def test_rule_model_and_controls_are_separate(self):
        self.assertEqual(self.events[0]["states"]["Nico"]["recommendation"], "Wait")
        self.assertEqual(self.speech[2]["states"]["Nico"]["recommendation"], "Atrium")
        self.assertEqual(self.speech[3]["states"]["Mara"]["recommendation"], "Garden")
        for name in PEOPLE:
            self.assertEqual(self.speech[-1]["states"][name]["recommendation"], "Atrium")
            self.assertEqual(self.end["votes"]["final"][name], "Garden")
            self.assertEqual(self.end["controls"]["notice"][name], "Garden")
            self.assertEqual(self.end["controls"]["soundcheck"][name], "Wait")
            self.assertEqual(self.end["controls"]["chairs"][name], "Atrium")
            self.assertNotIn("drilling", self.request(name, "without_notice")["observation"].lower())
            self.assertFalse(self.request(name, "evidence_only")["context_turns"])
            weak = self.request(name, "weaker_notice")
            self.assertAlmostEqual(weak["state"]["probabilities"]["garden_quiet"], 36 / 47)
            self.assertEqual(weak["state"]["recommendation"], "Garden")
            self.assertIn("55%", weak["observation"])
            self.assertNotIn("55%", self.request(name, "final")["observation"])

    def test_complete_and_aborted_journals(self):
        logged = list(map(json.loads, (self.path / "beliefs.jsonl").read_text().splitlines()))
        self.assertEqual(logged, self.events)
        ids = [e["request_id"] for e in logged if e["event"] == "request"]
        self.assertEqual(len(set(ids)), self.end["requests"])
        self.assertEqual(ids, [e["request_id"] for e in logged if e["event"] == "response"])
        with self.assertRaises(FileExistsError):
            run_beliefs(self.path, scripted_probe)
        other = self.path / "partial"
        other.mkdir()

        def fail(*_):
            raise MemoryError("private diagnostic")
        with self.assertRaises(MemoryError):
            run_beliefs(other, fail)
        partial = list(map(json.loads, (other / "beliefs.jsonl").read_text().splitlines()))
        self.assertEqual([r["event"] for r in partial], ["start", "request", "abort"])
        self.assertNotIn("private diagnostic", str(partial))
        with self.assertRaises(ValueError):
            write_replay(other / "wrong.html", [partial])

    def test_replay_html_is_inert(self):
        self.speech[0]["say"] = "</script><script>alert(1)</script>"
        path = self.path / "replay.html"
        write_replay(path, [self.events])
        self.assertNotIn(self.speech[0]["say"], path.read_text())
        with self.assertRaises(ValueError):
            write_replay(path, [self.events, self.events])


if __name__ == "__main__":
    unittest.main()
