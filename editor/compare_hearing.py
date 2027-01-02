"""Export matched A then B listening excerpts from one interaction_compare --divider-ab run."""

import argparse
import csv
import json
import wave
from pathlib import Path


def read_take(folder, seat, bypass):
    route = "bypass" if bypass else "divider"
    paths = list((folder / seat / route).glob("voices-*/voices.json"))
    if len(paths) != 1:
        raise ValueError(f"Expected one {seat}/{route} take. Use a fresh --out directory.")
    manifest = paths[0]
    doc = json.loads(manifest.read_text())
    if doc["listener"] != seat or doc["bypassDivider"] != bypass:
        raise ValueError(f"Wrong seat or route in {manifest}")
    with wave.open(str(manifest.with_name("meeting.wav")), "rb") as src:
        if (src.getframerate(), src.getnchannels(), src.getsampwidth(), src.getnframes()) != (
                doc["sampleRate"], 2, 2, doc["frames"]):
            raise ValueError(f"Unexpected WAV format in {manifest.parent}")
        pcm = src.readframes(doc["frames"])
        if len(pcm) != 4 * doc["frames"]:
            raise ValueError(f"Incomplete WAV in {manifest.parent}")
    return doc, pcm


def excerpt(folder, seat, turn):
    a, pcm_a = read_take(folder, seat, False)
    b, pcm_b = read_take(folder, seat, True)
    for key in ("performance", "comparison", "voices", "gain", "frames", "sampleRate", "unitsPerFrame",
                "dividerCm", "roomDb", "trolleyDb", "trolleyFirst", "trolleyEnd"):
        if a[key] != b[key]:
            raise ValueError(f"{seat} has mismatched {key}")
    # Match the Studio preroll on the emission clock, even for a skipped turn.
    comparison = json.loads((folder / Path(a["comparison"]).name).read_text())
    start = comparison["branches"]["both"]["turns"][turn - 1]["start"]
    rate = a["sampleRate"]
    first = max(0, round(start / a["unitsPerFrame"] - 0.15 * rate))
    target = folder / f"{seat}-AB.wav"
    with wave.open(str(target), "wb") as dst:
        dst.setparams((2, 2, rate, 0, "NONE", "NONE"))
        dst.writeframes(pcm_a[4 * first:])
        dst.writeframes(bytes(4 * round(0.75 * rate)))
        dst.writeframes(pcm_b[4 * first:])
    print(f"{target}    A divider, B bypass at {(a['frames'] - first) / rate + .75:.3f} s")
    for route, doc in (("A divider", a), ("B bypass", b)):
        for t in doc["turns"][turn - 1:]:
            if not t["spoken"]:
                continue
            clear = 100 * t["clearUnits"] / t["spokenUnits"] if "clearUnits" in t else None
            yield (seat, route, doc["dividerCm"], t["turn"], t["speaker"], t["path"], t["levelDb"],
                   t["lossDb"], 1000 * t["delayUnits"] / (rate * doc["unitsPerFrame"]),
                   t.get("overlapSnrDb"), clear, t.get("heard"), doc["performance"])


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folder", type=Path, help="Fresh --out directory for one comparison")
    cli.add_argument("--turn", type=int, choices=range(1, 9), default=7, help="First turn to include")
    args = cli.parse_args()
    seats = sorted(p.parent.name for p in args.folder.glob("*/divider") if p.is_dir())
    if not seats:
        cli.error("No divider takes. Run interaction_compare with --listen all --divider-ab.")
    rows = [row for seat in seats for row in excerpt(args.folder, seat, args.turn)]
    with (args.folder / "hearing.csv").open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(("listener", "route", "divider_cm", "turn", "speaker", "path", "level_db",
                         "loss_db", "delay_ms", "overlap_snr_db", "clear_percent", "heard", "performance"))
        writer.writerows(rows)


if __name__ == "__main__":
    main()
