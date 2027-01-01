"""End-to-end check of all four bundled failures without a local archive."""
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def check_replay(executable, out):
    runner = Path(__file__).with_name("replay_repairs.py")
    subprocess.run([sys.executable, "-B", runner, "--example", "--intent-study",
                    "--exe", executable, "--out", out], check=True)
    with (out / "replay.csv").open() as stream:
        trials = list(csv.DictReader(stream))
    assert len(trials) == 12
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


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        check_replay(sys.argv[1], Path(folder) / "trial")
