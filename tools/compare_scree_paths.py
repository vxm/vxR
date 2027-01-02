"""Compare unclamped 4K Sun Court RGB64 frames at the original 58 bright pixels.

Run from the checkout root. Supply additional .npy paths or render stems.
Coordinates use zero-based x, y in the raw array, matching RenderProcess.
The two-sample original selects locations. Its extreme values bias this set,
so the report also measures the brightest 58 in each run independently.
"""
import argparse
import csv
import json
from pathlib import Path

import numpy as np


ORIGINAL = Path("images/brutalist/heat/scree-4k")
HEIGHT, WIDTH = 2160, 3840
Y = np.array([.2126729, .7151522, .0721750])
THRESHOLD = 100.


def verify_scene(scene):
    # PerfStats::fnv1aFile uses a project-specific initial value.
    data = Path(scene["path"]).read_bytes()
    fingerprint = 1469598103934665603
    for byte in data:
        fingerprint = ((fingerprint ^ byte) * 1099511628211) & 0xffffffffffffffff
    if len(data) != scene["bytes"] or f"{fingerprint:016x}" != scene["fnv1a64"]:
        raise ValueError("Original scene has changed since rendering")


def load(stem, original, baseline_spp=2):
    info = json.loads(Path(str(stem) + ".json").read_text())
    cfg = info["config"]
    spp = cfg["pixel_samples"]
    expected = HEIGHT * WIDTH * spp
    if (not info["checks"]["all_ok"] or info["build"]["fast_math"] or
            (cfg["height"], cfg["width"], cfg["ray_depth"]) != (HEIGHT, WIDTH, 10) or
            spp < 1 or info["counters"]["ray_primary"] != expected or
            info["checks"]["primary_rays_expected"] != expected):
        raise ValueError(f"{stem}: expected a complete fixed-sample 4K RGB64 run at depth ten")
    scene = info["scene"]
    if original is None:
        if (spp != baseline_spp or cfg["seed"] != 271828 or
                Path(scene["path"]).name != "scree-bank-rgb.vx"):
            raise ValueError(f"{stem}: expected the {baseline_spp}-sample Scree control")
        verify_scene(scene)
    else:
        if any(scene[k] != original["scene"][k] for k in ("fnv1a64", "bytes")):
            raise ValueError(f"{stem}: scene fingerprint differs from the original")
        for key in ("accel", "manifold", "caustics", "split_glass", "light_paths"):
            if cfg[key] != original["config"][key]:
                raise ValueError(f"{stem}: different {key} setting")
    rgb = np.load(str(stem) + ".npy", mmap_mode="r", allow_pickle=False)
    if rgb.shape != (HEIGHT, WIDTH, 3) or rgb.dtype != np.float64:
        raise ValueError(f"{stem}: expected a 2160 by 3840 array of binary64 RGB triples")
    # Keep only one luminance plane per run. No denoising, display mapping or clipping.
    with np.errstate(invalid="ignore", over="ignore"):
        values = (rgb @ Y).ravel()
        total = values.sum()
    if not np.isfinite(total) or total <= 0:
        raise ValueError(f"{stem}: nonfinite pixels or nonpositive total luminance")
    return info, values


def describe(stem, info, values, indices):
    total = values.sum()
    original = values[indices]
    bright = values > THRESHOLD
    count = int(bright.sum())
    share = float(values[bright].sum() / total)
    bright[indices] = False
    new = np.flatnonzero(bright)
    median, p95, p99, p999, p9999 = np.percentile(values, [50, 95, 99, 99.9, 99.99])
    result = dict(stem=str(stem), spp=info["config"]["pixel_samples"],
                  seed=info["config"]["seed"], workers=info["config"]["threads"],
                  render_seconds=info["timings_sec"]["render_wall"],
                  mean_Y=float(values.mean()), median_Y=float(median), p95_Y=float(p95),
                  p99_Y=float(p99), p99_9_Y=float(p999), p99_99_Y=float(p9999),
                  max_Y=float(values.max()), pixels_above_100=count, fraction_of_Y_above_100=share)
    result["original_58"] = dict(above_100=int((original > THRESHOLD).sum()),
                                 median_Y=float(np.median(original)), max_Y=float(original.max()),
                                 fraction_of_Y=float(original.sum() / total))
    top = np.partition(values, -len(indices))[-len(indices):]
    result["brightest_58_fraction_of_Y"] = float(top.sum() / total)
    strongest = new[np.argsort(-values[new])[:5]]
    result["new_above_100"] = dict(count=int(new.size), fraction_of_Y=float(values[new].sum() / total),
                                  brightest=[dict(x=int(i % WIDTH), y=int(i // WIDTH),
                                                  Y=float(values[i])) for i in strongest])
    return result


def compare(stems):
    reports, columns = [], []
    first = baseline = None
    for stem in stems:
        info, values = load(stem, first)
        if first is None:
            first, baseline = info, values
            indices = np.flatnonzero(baseline > THRESHOLD)
            if len(indices) != 58:
                raise ValueError(f"{stem}: expected 58 original pixels, found {len(indices)}")
            indices = indices[np.argsort(-baseline[indices])]
        columns.append(values[indices])
        report = describe(stem, info, values, indices)
        if values is not baseline:
            delta = values - baseline
            np.abs(delta, out=delta)
            mean = float(delta.mean())
            median, p95 = np.percentile(delta, [50, 95], overwrite_input=True)
            report["absolute_change_from_original_Y"] = dict(
                median=float(median), p95=float(p95), mean=mean)
            del delta
        reports.append(report)
        del values
    rows = [[int(i % WIDTH), int(i // WIDTH), *ys] for i, ys in zip(indices, zip(*columns))]
    return reports, rows


def verify_replay(stem, trace, rows):
    """Require exactly one bit-identical replayed RGB mean per original pixel."""
    coords = {(x, y) for x, y, *_ in rows}
    rgb = np.load(str(stem) + ".npy", mmap_mode="r", allow_pickle=False)
    with trace.open() as events:
        if events.readline().split() != "x y sample bounce event R G B a b object".split():
            raise ValueError(f"{trace}: expected a vxr_replay trace")
        for line in events:
            x, y, _, _, kind, r, g, b, *_ = line.split()
            if kind != "mean":
                continue
            x, y = int(x), int(y)
            if (x, y) not in coords:
                raise ValueError(f"{trace}: unexpected or duplicate mean at {(x, y)}")
            coords.remove((x, y))
            if np.array([r, g, b], dtype=np.float64).tobytes() != rgb[y, x].tobytes():
                raise ValueError(f"{trace}: replay differs from {stem} at {(x, y)}")
    if coords:
        raise ValueError(f"{trace}: missing {len(coords)} means")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs", type=Path, nargs="*", help="Additional render stems or .npy files")
    parser.add_argument("--baseline", type=Path, default=ORIGINAL, help="Original Scree run")
    parser.add_argument("--xy", type=Path, help="Write the original 58 x y pairs for replay, no header")
    parser.add_argument("--csv", type=Path, help="Write x, y and raw Y for each run, brightest original first")
    parser.add_argument("--traces", type=Path, nargs="+",
                        help="Verify RGB64 replay logs, one per frame including the original first")
    args = parser.parse_args()
    stems = [p.with_suffix("") if p.suffix == ".npy" else p for p in [args.baseline, *args.runs]]
    inputs = {Path(str(s) + ext).resolve() for s in stems for ext in (".npy", ".json")}
    if args.traces:
        if len(args.traces) != len(stems):
            parser.error("Supply a trace for every frame, original first")
        inputs.update(p.resolve() for p in args.traces)
    outputs = [p.resolve() for p in (args.xy, args.csv) if p]
    if len(set(outputs)) != len(outputs) or inputs.intersection(outputs):
        parser.error("Use distinct output paths separate from the input frames")
    reports, rows = compare(stems)
    if args.traces:
        for stem, trace, report in zip(stems, args.traces, reports):
            verify_replay(stem, trace, rows)
            report["bit_exact_replayed_pixels"] = len(rows)
    if args.xy:
        args.xy.write_text("".join(f"{x} {y}\n" for x, y, *_ in rows))
    if args.csv:
        with args.csv.open("w", newline="") as out:
            writer = csv.writer(out)
            writer.writerow(["x", "y", *(str(s) + "_Y" for s in stems)])
            writer.writerows(rows)
    print(json.dumps(reports, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
