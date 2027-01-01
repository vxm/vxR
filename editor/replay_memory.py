"""Follow observers across distinct meetings. Each invocation reopens its series."""
import argparse
import csv
import json
import math
import subprocess
import tempfile
from pathlib import Path

from replay_repairs import EDITOR, FLAGS, GOALS, LOGS, MISSES, require, scripted_case, validate

# First twelve seeds in this range where a neutral control gave back the
# floor at least once. An illustrative sequence, not a prevalence estimate.
START = 216000000
OFFSETS = (12, 77, 86, 161, 183, 267, 311, 544, 561, 612, 712, 718)


def schedule(condition):
    if condition == "original":
        for seed, (request, relay, pattern, _) in MISSES.items():
            yield scripted_case(seed, request, relay, pattern), "neutral", "neutral"
        return
    offsets = range(len(OFFSETS)) if condition == "consecutive" else OFFSETS
    for t, offset in enumerate(offsets, 1):
        ivo = "neutral" if condition == "stable" or t <= 4 else "protect"
        nico = "protect" if condition == "stable" or t <= 5 or t >= 9 else "press"
        yield scripted_case(START + offset, 2100, 3000, "two"), ivo, nico


def replay(exe, out, condition):
    memory = out / (condition + ".json")
    last = {}
    for index, ((recording, settings, _, _), ivo, nico) in enumerate(schedule(condition), 1):
        assigned = {"Ivo": ivo, "Nico": nico}
        cmd = [exe, recording, "--policy", "repair", "--memory", memory,
               "--out", out / "logs" / condition, "--ivo-intent", ivo, "--nico-intent", nico]
        for key, flag in FLAGS.items():
            cmd.extend(["--" + flag, str(settings[key])])
        subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
        series = json.loads(memory.read_text())
        require(len(series["meetings"]) == index, "Series length changed during reload.")
        meeting = series["meetings"][-1]
        log = Path(meeting["log"])
        report = json.loads(log.read_text())
        validate(report, None, settings, assigned)
        units_ms = report["clock"]["unitsPerSecond"] / 1000
        evidence = {(e["seat"], e["actor"]): e for e in report["branches"]["both"]["inferences"]}
        require(meeting["seed"] == settings["speechSeed"] and len(evidence) == 6,
                "Expected a distinct meeting and six local observations.")
        for estimate in meeting["estimates"]:
            seat, actor = key = estimate["seat"], estimate["actor"]
            e = evidence.pop(key)
            before = last.get(key, {k: 1 / 3 for k in GOALS})
            refresh = series["refreshProbability"]
            prior = {k: (1 - refresh) * before[k] + refresh / 3 for k in GOALS}
            updated = e["bin"] > 0 and e["support"] >= report["intentModel"]["minimumSupport"]
            weights = {k: prior[k] * e["probabilities"][k] if updated else prior[k] for k in GOALS}
            p = estimate["posterior"]
            for k in GOALS:
                require(math.isclose(prior[k], estimate["prior"][k], abs_tol=1e-12, rel_tol=0.)
                        and math.isclose(p[k], weights[k] / sum(weights.values()), abs_tol=1e-12, rel_tol=0.),
                        "Belief differs from the observer's evidence history.")
            require(estimate["updated"] == updated and estimate["single"] == e["probabilities"],
                    "Update or single-meeting evidence mismatch.")
            last[key] = p
            # Truth is used only to score the completed observer estimates.
            goal = assigned[actor]
            row = dict(series=condition, meeting=index, seed=meeting["seed"], observer=seat, actor=actor,
                       goal=goal, behavior=e["behavior"], overlap_ms=round(e["overlap"] / units_ms, 3),
                       updated=updated, single=e["choice"], choice=estimate["choice"], top=max(p, key=p.get),
                       confidence=max(p.values()), correct="" if estimate["choice"] == "uncertain"
                       else int(estimate["choice"] == goal))
            for source in ("prior", "single", "posterior"):
                row.update({source + "_" + k: estimate[source][k] for k in GOALS})
            yield dict(row, log=str(log.relative_to(out)))
        require(not evidence, "A seat was omitted from memory.")


def study(exe, out):
    writer = None
    with (out / "confidence.csv").open("x", newline="") as stream:
        for condition in ("original", "stable", "changing", "consecutive"):
            for row in replay(exe, out, condition):
                if writer is None:
                    writer = csv.DictWriter(stream, fieldnames=row)
                    writer.writeheader()
                writer.writerow(row)
    def estimates(name):
        return [m["estimates"] for m in json.loads((out / (name + ".json")).read_text())["meetings"]]
    stable, changing = estimates("stable"), estimates("changing")
    require(stable[:4] == changing[:4] and stable[4:] != changing[4:],
            "The paired replays must agree before the first change and diverge afterwards.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=EDITOR / "build/interaction_compare")
    parser.add_argument("--out", type=Path, help="New output directory")
    args = parser.parse_args()
    if args.out:
        folder = args.out.resolve()
        folder.mkdir(parents=True)
    else:
        base = LOGS / "memory"
        base.mkdir(parents=True, exist_ok=True)
        folder = Path(tempfile.mkdtemp(prefix="study-", dir=base))
    print(folder, flush=True)
    study(args.exe, folder)
