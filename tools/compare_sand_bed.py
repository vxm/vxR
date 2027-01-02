"""Measure the Sun Court sand junction and the fixed 8 x 8 shade region.

Run from the repository root. The default uses the three full frames and
the archived sparse measurements. --probe repeats the corrected renderer
and all four diagnostic passes at the 64 shaded pixels. This can take hours.
"""
import argparse
import csv
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from compare_scree_paths import ORIGINAL, THRESHOLD, load, Y
from inspect_scree import write_inspector

ROOT = ORIGINAL.parent
STEMS = [ROOT / name for name in ("scree-guided-6spp-4k", "scree-bed-6spp-4k", "scree-bed-12spp-4k")]
LINE = [(x, 1550) for x in (1618, 1630, 1641, 1645, 1648, 1651, 1655, 1666, 1678)]
SHADE = [(1780 + 61*i, 1500 + 23*j) for j in range(8) for i in range(8)]
SEEDS = [9165319 + 395411*i for i in range(16)]
SAMPLES = 4096


def read_means(path, points):
    # Sparse runs must contain one RGB64 pixel mean per requested point.
    table = np.loadtxt(path, skiprows=1, usecols=(0, 1, 2, 5, 6, 7), ndmin=2)
    if (not np.array_equal(table[:, :2], points) or not np.all(table[:, 2] == -1)
            or not np.all(np.isfinite(table)) or np.any(table[:, 3:] < 0)):
        raise ValueError(f"{path}: invalid or misaligned sparse results")
    return table[:, 3:] @ Y


def probe(binary, directory):
    """Vary the solar proposal and isolate a source without changing the scene."""
    scene = ROOT / "scree-bank-rgb.vx"

    def run(name, points, samples, seed, *options):
        xy = directory / (name + ".xy")
        out = directory / (name + ".txt")
        np.savetxt(xy, points, fmt="%d")
        subprocess.run([binary, scene, xy, str(samples), str(seed), out, "1", "--means", *options],
                       check=True, stdout=subprocess.DEVNULL)
        return read_means(out, points)

    line = run("contour", LINE, 2048, 271828)

    def region(name, *options):
        return np.stack([run(f"{name}-{seed}", SHADE, SAMPLES, seed, *options) for seed in SEEDS])

    guided = region("bed")
    reference = region("reference", "--reference")
    narrow = region("narrow", "--narrow-reference")
    remaining = region("remaining", "--exclude-pore-sun")
    remaining_ref = region("remaining-ref", "--reference", "--exclude-pore-sun")
    return line, guided.mean(axis=0), [a.mean(axis=1) for a in
            (guided, reference, narrow, guided - remaining, reference - remaining_ref)]


def paired_summary(guided, reference):
    # Independent units are the seeds. Each observation is a region mean.
    delta = guided - reference
    return dict(seeds=len(delta), guided_Y=float(guided.mean()), reference_Y=float(reference.mean()),
                difference_Y=float(delta.mean()), relative_difference=float(delta.mean()/reference.mean()),
                paired_standard_error=float(delta.std(ddof=1)/np.sqrt(len(delta))))


def sparse(binary):
    docs = Path(__file__).resolve().parents[1] / "docs"
    with (docs / "sand-bed-pixels.csv").open() as f:
        rows = list(csv.DictReader(f))
    if [(int(r["x"]), int(r["y"])) for r in rows] != LINE + SHADE:
        raise ValueError("Probe coordinates differ from the study")
    before = np.array([float(r["before_Y"]) for r in rows])
    if binary:
        with tempfile.TemporaryDirectory() as tmp:
            line, region, runs = probe(binary, Path(tmp))
        after = np.concatenate([line, region])
    else:
        after = np.array([float(r["after_Y"]) for r in rows])
        with (docs / "sand-bed-seeds.csv").open() as f:
            seeds = list(csv.DictReader(f))
        if [int(r["seed"]) for r in seeds] != SEEDS:
            raise ValueError("Expected the recorded 16 matched seeds")
        runs = [np.array([float(r[key]) for r in seeds])
                for key in ("after_Y", "after_reference_Y", "narrow_reference_Y",
                            "pore_sun_Y", "reference_pore_sun_Y")]
    guided, ref, narrow, sun, ref_sun = runs
    if (not np.all(np.isfinite(runs)) or np.any(np.array(runs) < 0) or
            np.any(guided < sun) or np.any(ref < ref_sun) or
            not np.isclose(after[len(LINE):].mean(), guided.mean(), rtol=1e-12, atol=0)):
        raise ValueError("Sparse results disagree or contain invalid radiance")
    study = dict(isotropic=paired_summary(guided, ref), narrow=paired_summary(guided, narrow),
                 pore_sun=paired_summary(sun, ref_sun), remaining=paired_summary(guided-sun, ref-ref_sun))
    notes = []
    for i, (x,y) in enumerate(LINE + SHADE):
        method = ("Contour · 2,048 samples, seed 271828" if i < len(LINE) else
                  "Shade · 16 seeds × 4,096 samples")
        notes.append(f"{method} at the centre ({x}, {y}) · before Y {before[i]:.6g} · after Y {after[i]:.6g}.")
    return study, notes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, help="Optional path to the corrected vxr_replay")
    args = parser.parse_args()
    frames, baseline = [], None
    for stem, spp in zip(STEMS, (6, 6, 12)):
        info, values = load(stem, baseline, baseline_spp=6)
        baseline = baseline or info
        cfg = info["config"]
        if (cfg["pixel_samples"] != spp or cfg["seed"] != 271828 or
                info["scene"]["fnv1a64"] != "af31ea4d7c4260e5"):
            raise ValueError(f"{stem}: wrong scene, samples or seed")
        hot = values > THRESHOLD
        frames.append(dict(stem=str(stem), spp=spp, workers=cfg["threads"],
                           render_seconds=info["timings_sec"]["render_wall"],
                           mean_Y=float(values.mean()), max_Y=float(values.max()),
                           pixels_above_100=int(hot.sum()),
                           fraction_of_Y_above_100=float(values[hot].sum()/values.sum())))
    study, notes = sparse(args.probe)
    write_inspector(STEMS, ROOT / "scree-bed-inspector.html", frames, LINE + SHADE, notes, bed=True)
    print(json.dumps(dict(frames=frames, shade=study), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
