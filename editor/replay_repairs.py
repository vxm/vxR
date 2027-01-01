"""Replay the four lost notices or the full speech-length validation set offline."""
import argparse
import csv
import json
import math
import statistics
import subprocess
import tempfile
from pathlib import Path

EDITOR = Path(__file__).resolve().parent
LOGS = EDITOR.parent / "images/editor/interactions"
ARCHIVE = LOGS / "endings-20270101215724/validation"
FLAGS = {"dividerCm": "divider-cm", "noiseDb": "noise-db", "maraMs": "mara-ms",
         "beaMs": "bea-ms", "ivoEarlyMs": "ivo-early-ms", "nicoEarlyMs": "nico-early-ms",
         "requestMs": "request-ms", "relayMs": "relay-ms", "speechSeed": "speech-seed"}
# Controls for checkouts without the original local recording and log archive.
# Each entry contains the two speech lengths, delay pattern and original interrupter.
MISSES = {98500064: (2100, 1600, "late", "Ivo"), 99500042: (1200, 3000, "two", "Nico"),
          99500073: (2100, 3000, "two", "Ivo"), 100500057: (1550, 3000, "late", "Nico")}
GOALS = ("neutral", "protect", "press")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def scripted_case(seed, request, relay, pattern):
    late = pattern == "late"
    settings = dict(dividerCm=142, noiseDb=0, trolley=True, onRequest=True,
                    maraMs=1250 if late else 600, beaMs=1250 if late else 250,
                    ivoEarlyMs=500, nicoEarlyMs=900 if late else 1000,
                    requestMs=request, relayMs=relay, speechSeed=seed)
    return EDITOR / "examples/Meeting.v1.jsonl", settings, None, ""


def fresh_cases():
    seed = 161000000
    for pattern in ("two", "late"):
        for request in (700, 1000, 1200, 1550, 2100):
            for relay in (1100, 1600, 2000, 2350, 3000):
                for _ in range(6):
                    yield scripted_case(seed, request, relay, pattern)
                    seed += 1


def cases(archive, full):
    if archive is None:
        for seed, (request, relay, pattern, _) in MISSES.items():
            yield scripted_case(seed, request, relay, pattern)
        return
    with (archive / "paired.csv").open(newline="") as f:
        controls = [r for r in csv.DictReader(f) if r["policy"] == "anticipate" and r["branch"] == "both"]
    missed = {int(r["seed"]) for r in controls if int(r["notice_lost"])}
    require(missed == set(MISSES), "Archived misses differ from the four validation cases.")
    require(len({r["seed"] for r in controls}) == len(controls) == 300,
            "Expected exactly 300 distinct anticipation controls.")
    for row in controls:
        seed = int(row["seed"])
        if not full and seed not in missed:
            continue
        path = archive / row["log"]
        old = json.loads(path.read_text())
        require(old["settings"]["speechSeed"] == seed and old["settings"]["policy"] == "anticipate",
                f"Incorrect archived log for seed {seed}.")
        yield Path(old["recording"]), old["settings"], old, str(path)


def validate(doc, old, settings, intents):
    control = doc["anticipationControl"]
    trial = doc["branches"]["both"]
    seed = settings["speechSeed"]
    require(doc["settings"]["policy"] == "repair" and doc["settings"]["intentions"] == intents,
            f"Wrong policy or private intentions for {seed}.")
    require(all(doc["settings"][key] == settings[key] for key in (*FLAGS, "trolley", "onRequest")),
            f"Changed experimental settings for {seed}.")
    require(control["policy"] == "anticipate" and len(control["turns"]) == len(trial["turns"]) == 8,
            f"Incomplete control or trial for {seed}.")
    require(trial["requested"] == control["requested"], f"Request policy changed for {seed}.")
    if old is None:
        return
    require(all(doc[key] == old[key] for key in ("recording", "initial", "schedule")),
            f"Recording or opening evidence changed for {seed}.")
    for line, archived in zip(control["turns"], old["branches"]["both"]["turns"]):
        require(all(line[k] == archived[k] for k in ("speaker", "start", "end", "states", "cards", "action")),
                f"Archived timing or state mismatch for {seed}, turn {line['turn']}.")
        for seat, before in archived["listeners"].items():
            require(all(line["listeners"][seat][k] == before[k] for k in ("overlap", "clear", "reception")),
                    f"Archived hearing mismatch for {seed}, turn {line['turn']}, listener {seat}.")


def measure(doc):
    scale = doc["clock"]["unitsPerSecond"] / 1000
    before, after = doc["anticipationControl"], doc["branches"]["both"]
    stats = {}
    for key, branch in (("before", before), ("after", after)):
        turns = branch["turns"]
        mara = turns[-1]["states"]["Mara"]
        stats[f"notice_{key}"] = int("notice" in mara["sources"])
        stats[f"Mara_{key}"] = mara["recommendation"]
        stats[f"meeting_{key}_ms"] = max(t["end"] for t in turns) / scale
        for i, seat in ((4, "Bea"), (6, "Mara")):
            stats[f"{seat}_overlap_{key}_ms"] = turns[i]["listeners"][seat]["overlap"] / scale
    stats["added_ms"] = stats["meeting_after_ms"] - stats["meeting_before_ms"]
    patient = doc["yieldControl"]["turns"]
    stats["saved_vs_yield_ms"] = max(t["end"] for t in patient) / scale - stats["meeting_after_ms"]
    stats["notice_always_yield"] = int("notice" in patient[-1]["states"]["Mara"]["sources"])
    require({r["seat"] for r in after["repairs"]} == {"Ivo", "Nico"}, "Incomplete floor decisions.")
    for repair in after["repairs"]:
        seat = repair["seat"]
        turn = after["turns"][repair["turn"] - 1]
        returned = repair["returned"]
        pause = repair["resumedAt"] - repair["stoppedAt"] if returned else 0
        if returned:
            require(repair["detected"] and turn["start"] < repair["stoppedAt"] < repair["resumedAt"] < turn["end"],
                    f"Invalid handback for {seat}.")
        prior = before["turns"][repair["turn"] - 1]
        require(turn["speaker"] == seat and turn["end"] - turn["start"] - pause == prior["end"] - prior["start"],
                f"Repair changed {seat}'s speech budget.")
        stats[f"{seat}_detected"] = int(repair["detected"])
        stats[f"{seat}_detection_ms"] = ((repair["detectedAt"] - turn["start"]) / scale
                                         if repair["detected"] else "")
        stats[f"{seat}_reason"] = repair["reason"]
        stats[f"{seat}_returned"] = int(returned)
        stats[f"{seat}_reaction_ms"] = (repair["stoppedAt"] - turn["start"]) / scale if returned else ""
        stats[f"{seat}_pause_ms"] = pause / scale if returned else ""
    return {k: round(v, 4) if isinstance(v, float) else v for k, v in stats.items()}


def observers(doc, original, log):
    """Score already emitted predictions against the operator's labels."""
    trial = doc["branches"]["both"]
    scale = doc["clock"]["unitsPerSecond"] / 1000
    seed = doc["settings"]["speechSeed"]
    subjects = {6: "Ivo", 8: "Nico"}
    seats = {turn["speaker"] for turn in trial["turns"]}
    expected = {(actor, seat) for actor in subjects.values() for seat in seats if actor != seat}
    result = []
    for item in trial["inferences"]:
        actor, seat = item["actor"], item["seat"]
        require((actor, seat) in expected and subjects.get(item["turn"]) == actor,
                f"Duplicate, self or invalid observation at {seed}.")
        expected.remove((actor, seat))
        p, score, decision = item["probabilities"], item["confidence"], item["choice"]
        require(set(p) == set(GOALS) and all(0 <= v <= 1 for v in p.values())
                and math.isclose(sum(p.values()), 1.) and math.isclose(max(p.values()), score),
                f"Invalid probabilities for {seat} watching {actor} at {seed}.")
        require(decision == "uncertain" or (decision in p and math.isclose(p[decision], score)),
                f"Inconsistent decision at {seed}.")
        require(0 <= item["bin"] <= 16 and item["overlap"] >= 0 and
                ((item["bin"] == 0 and item["behavior"] == "insufficient" and decision == "uncertain") or
                 (item["bin"] > 0 and item["behavior"] in ("continued", "stopped") and item["timeUnits"] is not None)),
                f"Inconsistent evidence at {seed}.")
        if original and actor != original:
            continue
        assigned = doc["settings"]["intentions"][actor]
        result.append(dict(seed=seed, actor=actor, observer=seat, assigned=assigned,
                           behavior=item["behavior"], bin=item["bin"], overlap_ms=round(item["overlap"] / scale, 4),
                           choice=decision, confidence=score, **{"p_" + k: p[k] for k in GOALS},
                           correct="" if decision == "uncertain" else int(decision == assigned), log=log))
    require(not expected, f"Missing observations at {seed}.")
    return result


def confidence(rows):
    """One record per actor and performance. Identical evidence has one vote."""
    first = rows[0]
    views = {(r["behavior"], r["bin"]): r for r in rows}
    for r in rows:
        peer = views[r["behavior"], r["bin"]]
        require(all(r[k] == peer[k] for k in ("choice", "p_protect", "p_neutral", "p_press")),
                f"Same evidence, different predictions at {r['seed']}.")
    choices = [r["choice"] for r in views.values()]
    abstained = choices.count("uncertain")
    decided = len(views) - abstained
    right = choices.count(first["assigned"])
    return dict(seed=first["seed"], actor=first["actor"], assigned=first["assigned"],
                observers=len(rows), distinct_views=len(views),
                choice=choices[0] if len(set(choices)) == 1 else "mixed",
                mean_confidence=statistics.mean(r["confidence"] for r in views.values()),
                mean_p_assigned=statistics.mean(r["p_" + r["assigned"]] for r in views.values()),
                coverage=decided / len(views), correct=right, wrong=decided-right, uncertain=abstained,
                log=first["log"])


def before_action(doc, actor):
    """Checks and outcomes that should be invariant before the first possible handback."""
    trial = doc["branches"]["both"]
    repair, = (r for r in trial["repairs"] if r["seat"] == actor)
    checks = [{k: v for k, v in c.items() if k != "return"} for c in repair["checks"]
              if repair["detectedAt"] is None or c["timeUnits"] <= repair["detectedAt"]]
    return (doc["anticipationControl"], trial["turns"][:repair["turn"] - 2],
            trial["turns"][repair["turn"] - 1]["start"], repair["detectedAt"], checks)


def replay(exe, out, case, intent):
    recording, settings, old, archived_path = case
    seed = settings["speechSeed"]
    intents = {"Ivo": "neutral", "Nico": "neutral"}
    original = MISSES[seed][-1] if seed in MISSES else ""
    if original:
        intents[original] = intent
    folder = out / "logs" / f"{seed}-{intent}"
    cmd = [exe, recording, "--policy", "repair", "--out", folder,
           "--ivo-intent", intents["Ivo"], "--nico-intent", intents["Nico"]]
    for key, flag in FLAGS.items():
        cmd.extend(["--" + flag, str(settings[key])])
    if not settings["trolley"]:
        cmd.append("--no-trolley")
    if not settings["onRequest"]:
        cmd.append("--scheduled")
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
    log, = folder.glob("comparison-*.json")
    doc = json.loads(log.read_text())
    validate(doc, old, settings, intents)
    stats = measure(doc)
    if old or original:
        require(bool(stats["notice_before"]) == (seed not in MISSES), f"Unexpected control outcome for {seed}.")
    if original:
        expected = "Nico" if doc["anticipationControl"]["requestReceived"] else "Ivo"
        require(original == expected, f"Original interruption differs for {seed}.")
    row = dict(seed=seed, original_interrupter=original, intent=intent, **stats,
               archive_verified=int(old is not None), original_log=archived_path, log=str(log.relative_to(out)))
    return row, observers(doc, original, row["log"]), before_action(doc, original) if original else None


def summary(scope, intent, rows):
    before = sum(r["notice_before"] for r in rows)
    after = sum(r["notice_after"] for r in rows)
    recovered = sum(r["notice_after"] > r["notice_before"] for r in rows)
    returns = sum(r["Ivo_returned"] + r["Nico_returned"] for r in rows)
    return dict(scope=scope, intent=intent, trials=len(rows), archive_verified=sum(r["archive_verified"] for r in rows),
                before=before, after=after, recovered=recovered, new_losses=before+recovered-after,
                handbacks=returns, mean_added_ms=round(sum(r["added_ms"] for r in rows) / len(rows), 3),
                always_yield=sum(r["notice_always_yield"] for r in rows),
                mean_saved_vs_yield_ms=round(sum(r["saved_vs_yield_ms"] for r in rows) / len(rows), 3))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=EDITOR / "build/interaction_compare")
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--archive", type=Path, help="Validation directory containing paired.csv")
    source.add_argument("--example", action="store_true", help="Use the bundled four cases without archive checks")
    source.add_argument("--fresh", action="store_true", help="Use 300 separate performances of the bundled meeting")
    parser.add_argument("--all", action="store_true", help="Also check the 296 previously successful cases")
    parser.add_argument("--intent-study", action="store_true", help="Vary only the original interrupter's intention")
    parser.add_argument("--out", type=Path, help="New directory for CSVs and all replay logs")
    args = parser.parse_args()
    archive = args.archive or (ARCHIVE if not args.example and ARCHIVE.exists() else None)
    if args.fresh:
        if args.all or args.intent_study:
            parser.error("--fresh runs the separate neutral test only")
    elif archive is None:
        if args.all:
            parser.error("--all requires the validation archive")
        print("Bundled meeting only. No archived controls verified.")
    root = args.out.parent if args.out else LOGS
    root.mkdir(parents=True, exist_ok=True)
    out = args.out or Path(tempfile.mkdtemp(prefix="repairs-", dir=root))
    if args.out:
        out.mkdir()
    rows, predictions, scores = [], [], []
    intents = GOALS if args.intent_study else ("neutral",)
    for case in (fresh_cases() if args.fresh else cases(archive, args.all)):
        baseline = None
        for intent in (intents if case[1]["speechSeed"] in MISSES else ("neutral",)):
            row, estimates, prefix = replay(args.exe, out, case, intent)
            if intent == "neutral":
                baseline = prefix
            require(prefix == baseline, f"Pre-action controls differ in {row['seed']}.")
            rows.append(row)
            predictions.extend(estimates)
            for actor in sorted({r["actor"] for r in estimates}):
                scores.append(confidence([r for r in estimates if r["actor"] == actor]))
    if args.fresh:
        totals = [summary("fresh", "neutral", rows)]
    else:
        totals = [summary("missed", intent, [r for r in rows if r["intent"] == intent and r["original_interrupter"]])
                  for intent in intents]
    if args.all:
        totals.insert(0, summary("all", "neutral", [r for r in rows if r["intent"] == "neutral"]))
    for filename, records in (("replay.csv", rows), ("summary.csv", totals),
                              ("observers.csv", predictions), ("confidence.csv", scores)):
        with (out / filename).open("x", newline="") as f:
            writer = csv.DictWriter(f, records[0].keys())
            writer.writeheader()
            writer.writerows(records)
    print((out / "summary.csv").read_text(), end="")
    print("inferred,episodes,wrong_calls")
    for choice in (*GOALS, "uncertain", "mixed"):
        group = [r for r in scores if r["choice"] == choice]
        if group:
            wrong = sum(r["assigned"] != choice for r in group) if choice in GOALS else "-"
            print(f"{choice},{len(group)},{wrong}")
    print("Saved replay in", out)


if __name__ == "__main__":
    main()
