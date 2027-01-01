"""Offline integration test of the matched speech-length CLI and its written logs."""
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def check_study(executable, recording, parent):
    args = [executable, recording, "--out", parent, "--length-study", "--divider-cm", "142",
            "--mara-ms", "600", "--ivo-early-ms", "500", "--nico-early-ms", "1000"]
    for invalid in (["--policy", "elapsed"], ["--request-ms", "700"], ["--speech-seed", "-1"]):
        assert subprocess.run(args + invalid, capture_output=True).returncode != 0
    subprocess.run(args, check=True)
    folder, = Path(parent).glob("length-*")
    with (folder / "length.csv").open() as file:
        rows = list(csv.DictReader(file))
    with (folder / "length-summary.csv").open() as file:
        totals = list(csv.DictReader(file))
    assert len(rows) == 225 and len(totals) == 3
    assert len({row["seed"] for row in rows}) == 75
    assert len({(row["request_ms"], row["relay_ms"]) for row in rows}) == 25
    assert len({row["log"] for row in rows}) == 225
    modes = ["always-yield", "elapsed", "anticipate"]
    for i in range(0, len(rows), 3):
        trio = rows[i:i + 3]
        assert [r["policy"] for r in trio] == modes
        for index, row in enumerate(trio):
            doc = json.loads((folder / row["log"]).read_text())
            branch = doc["branches"]["both"]
            if index == 0:
                settings, reference = doc["settings"], branch
            assert doc["yieldControl"] == reference
            assert doc["settings"] == dict(settings, policy=row["policy"])
            assert branch["decisions"][0] == reference["decisions"][0]
            assert int(row["seed"]) == settings["speechSeed"]
            for turn, field in ((4, "request_ms"), (6, "relay_ms")):
                line = branch["turns"][turn]
                assert line["end"] - line["start"] == int(row[field]) * 3000
            end = max(t["end"] for t in branch["turns"])
            saved = max(t["end"] for t in reference["turns"]) - end
            assert abs(saved / 3000 - float(row["saved_ms"])) < 0.0001
            assert int(row["notice_received"]) == ("notice" in branch["turns"][-1]["states"]["Mara"]["sources"])
            assert int(row["ending_checks"]) == sum(len(d.get("endingChecks", [])) for d in branch["decisions"])
    for mode, summary in zip(modes, totals):
        assert summary["policy"] == mode and int(summary["trials"]) == 75
        group = [row for row in rows if row["policy"] == mode]
        for field in ("early_starts", "false_early_starts", "ending_checks", "interrupted_receptions"):
            assert int(summary[field]) == sum(int(row[field]) for row in group)
        assert int(summary["Mara_has_notice"]) == sum(int(row["notice_received"]) for row in group)
        assert abs(float(summary["total_saved_ms"]) - sum(float(r["saved_ms"]) for r in group)) < 0.01
    assert int(totals[0]["early_starts"]) == 0 and int(totals[2]["early_starts"]) > 0


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        check_study(sys.argv[1], sys.argv[2], temp)
