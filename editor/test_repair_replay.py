"""End-to-end check of all four bundled failures without a local archive."""
import csv
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile


def check_observers(out, trials):
    with (out / "observers.csv").open() as stream:
        predictions = list(csv.DictReader(stream))
    with (out / "confidence.csv").open() as stream:
        scores = list(csv.DictReader(stream))
    assert len(predictions) == 36 and len(scores) == 12
    assert {r["log"] for r in scores} == {r["log"] for r in trials}
    forecasts = {}
    for trial in trials:
        rows = [r for r in predictions if r["log"] == trial["log"]]
        score, = (r for r in scores if r["log"] == trial["log"])
        actor, goal = trial["original_interrupter"], trial["intent"]
        assert len(rows) == 3 and {r["observer"] for r in rows} == {"Mara", "Ivo", "Bea", "Nico"} - {actor}
        assert all((r["actor"], r["assigned"], r["seed"]) == (actor, goal, trial["seed"])
                   for r in [*rows, score])
        views = {}
        for row in rows:
            p = {k: float(row["p_" + k]) for k in ("neutral", "protect", "press")}
            assert all(0 <= v <= 1 for v in p.values()) and math.isclose(sum(p.values()), 1.)
            assert math.isclose(max(p.values()), float(row["confidence"]))
            chosen = row["choice"]
            if chosen == "uncertain":
                assert row["correct"] == ""
            else:
                assert p[chosen] == max(p.values()) and int(row["correct"]) == (chosen == goal)
            # Identical behavior gets the same posterior even if the
            # experimenter assigned a different private goal.
            key = row["behavior"], row["bin"]
            assert forecasts.setdefault(key, (p, chosen)) == (p, chosen)
            views[key] = chosen
        assert int(score["distinct_views"]) == len(views)
        assert int(score["correct"]) == list(views.values()).count(goal)
        unknown = list(views.values()).count("uncertain")
        assert int(score["uncertain"]) == unknown
        assert math.isclose(float(score["coverage"]), (len(views) - unknown) / len(views))
        assert int(score["wrong"]) == len(views) - unknown - int(score["correct"])


def check_replay(executable, out):
    runner = Path(__file__).with_name("replay_repairs.py")
    subprocess.run([sys.executable, "-B", runner, "--example", "--intent-study",
                    "--exe", executable, "--out", out], check=True)
    with (out / "replay.csv").open() as stream:
        trials = list(csv.DictReader(stream))
    assert len(trials) == 12
    check_observers(out, trials)
    for seed in {r["seed"] for r in trials}:
        rows = {r["intent"]: r for r in trials if r["seed"] == seed}
        assert set(rows) == {"neutral", "protect", "press"}
        controls, detections = [], []
        for goal, row in rows.items():
            doc = json.loads((out / row["log"]).read_text())
            actor = row["original_interrupter"]
            controls.append(doc["anticipationControl"])
            branch = doc["branches"]["both"]
            repair, = (r for r in branch["repairs"] if r["seat"] == actor)
            detections.append(repair["detectedAt"])
            assert repair["detected"] and row["notice_before"] == "0"
            assert int(row["notice_after"]) == (goal != "press")
            assert doc["settings"]["intentions"][actor] == goal
            assert "intentions" not in branch["turns"][-1]["states"][actor]
            assert row["archive_verified"] == "0"
            if goal == "neutral":
                assert repair["returned"]
                assert repair["stoppedAt"] - repair["detectedAt"] == 50 * 3000
                assert branch["requestReceived"] and branch["relayed"]
                events = branch["events"]
                assert all(a["timeUnits"] <= b["timeUnits"] for a, b in zip(events, events[1:]))
                for event, when in (("floorReturned", "stoppedAt"), ("speechResumed", "resumedAt")):
                    assert any(e["event"] == event and e["seat"] == actor and
                               e["timeUnits"] == repair[when] for e in events)
                for e in events:
                    if e["event"] == "repairCheck":
                        item = branch["repairs"][e["repairIndex"]]
                        assert item["checks"][e["checkIndex"]]["timeUnits"] == e["timeUnits"]
        assert len(set(detections)) == 1
        assert controls[0] == controls[1] == controls[2]


def check_memory(executable, out):
    runner = Path(__file__).with_name("replay_memory.py")
    subprocess.run([sys.executable, "-B", runner, "--exe", executable, "--out", out], check=True)
    with (out / "confidence.csv").open() as stream:
        rows = list(csv.DictReader(stream))
    assert len(rows) == (4 + 3 * 12) * 6
    assert all(r["actor"] != r["observer"] for r in rows)
    assert all(r["choice"] == "uncertain" for r in rows if r["series"] == "consecutive")
    # Same 150 ms stop on two different occasions. History changes the
    # conclusion, then a 100 ms stop supports the reversal.
    nico = {int(r["meeting"]): r for r in rows if r["series"] == "changing"
            and r["observer"] == "Mara" and r["actor"] == "Nico"}
    assert nico[4]["overlap_ms"] == nico[9]["overlap_ms"] == "150.0"
    assert nico[4]["single"] == nico[9]["single"] == "uncertain"
    assert [nico[i]["choice"] for i in (4, 6, 9, 10)] == ["protect", "press", "uncertain", "protect"]
    assert float(nico[10]["posterior_protect"]) > .99
    assert not any(label in (out / "changing.json").read_text() for label in ('"intentions"', '"goal"', '"assigned"'))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        check_replay(sys.argv[1], Path(folder) / "trial")
        check_memory(sys.argv[1], Path(folder) / "memory")
