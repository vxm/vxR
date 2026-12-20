"""Measure five consecutive 4K Garden dolly EXRs with NumPy and the bundled TinyEXR.

No motion compensation is applied to this diagnostic. Differences include
real movement, especially on silhouettes, reflective surfaces and highlights.
"""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np


ROOT = Path(__file__).resolve().parents[1]
# Same half-open row and column windows as the original stable-sampling study.
REGIONS = {"full": np.s_[:, :],
           "bunny": np.s_[730:1390, 1650:2180],
           "wall": np.s_[100:620, 990:1270],
           "glass": np.s_[1230:1620, 2440:2810],
           "dogs": np.s_[1700:2000, 1680:2170]}


def read_sequence(reader, directory, numbers):
    frames = np.empty((len(numbers), 2160, 3840), dtype=np.float64)
    for index, frame in zip(numbers, frames):
        path = directory / f"garden.{index:04d}.exr"
        stream = subprocess.check_output([reader, path])
        frame[:] = np.frombuffer(stream, dtype=np.float64).reshape(frame.shape)
    return frames


def transition(a, b):
    diff = np.abs(a - b)
    # Reproduce the exposure-stop threshold and dark-pixel floor used previously.
    stops = np.abs(np.log2((np.maximum(a, 0) + .001) / (np.maximum(b, 0) + .001)))
    median, tail = np.quantile(diff, [.5, .999])
    return dict(relative_mad_pct=100 * diff.mean() / a.mean(),
                median_abs=median, p999_abs=tail,
                over_tenth_stop_pct=100 * np.mean(stops > .1),
                mean_change_pct=100 * (b.mean() / a.mean() - 1))


def measure(frames):
    means = frames.mean(axis=(1, 2))
    if not np.all(means > 0):
        raise ValueError("Relative brightness requires positive mean luminance in each region")
    pairs = [transition(a, b) for a, b in zip(frames, frames[1:])]
    return dict(pairs=pairs, mean_luminance=means.tolist(),
                peak_luminance=frames.max(axis=(1, 2)).tolist(),
                average={k: np.mean([p[k] for p in pairs]) for k in pairs[0]})


def contrast(frames):
    # Suppress isolated flashes before measuring one-pixel gradients.
    m = np.median(frames, axis=0)
    return np.hypot(m[:-1, 1:] - m[:-1, :-1], m[1:, :-1] - m[:-1, :-1])


def compare(a, b):
    # Reuse the reference's strongest 5% of edges in both measurements.
    # A perfectly frozen frame could also score well. Inspect the EXRs for trails.
    source = contrast(a)
    edges = (source >= np.quantile(source, .95)) & (source > 0)
    detail = np.median(contrast(b)[edges] / source[edges]) if edges.any() else None
    drift = 100 * (b.mean(axis=(1, 2)) / a.mean(axis=(1, 2)) - 1)
    return dict(median_edge_retention_pct=100 * detail if detail is not None else None,
                mean_brightness_change_pct=100 * (b.mean() / a.mean() - 1),
                max_abs_brightness_change_pct=np.abs(drift).max())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, default=ROOT / "images/garden-stable")
    parser.add_argument("--after", type=Path, default=ROOT / "images/garden-temporal")
    parser.add_argument("--start", type=int, default=0,
                        help="First frame number (default 0). Use 88 for garden.0088.exr through garden.0092.exr.")
    parser.add_argument("--stable-only", action="store_true")
    parser.add_argument("--output", type=Path, help="Optional JSON report")
    args = parser.parse_args()
    if args.start < 0:
        parser.error("--start must be nonnegative")
    numbers = list(range(args.start, args.start + 5))
    if args.output and args.output.suffix.lower() == ".exr":
        parser.error("Choose a separate JSON file for the report")
    paths = {"before": args.before}
    if not args.stable_only:
        paths["after"] = args.after
    with tempfile.TemporaryDirectory(prefix="vxr-temporal-") as tmp:
        reader = Path(tmp) / "exr_luminance"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-pthread",
                        "-fno-fast-math", "-ffp-contract=off", "-I", ROOT / "third_party/tinyexr",
                        ROOT / "tools/exr_luminance.cpp", ROOT / "source/tinyexr_impl.cpp",
                        "-lz", "-o", reader], check=True)
        frames = {k: read_sequence(reader, path, numbers) for k, path in paths.items()}

    report = {"paths": {key: str(path) for key, path in paths.items()}, "frame_numbers": numbers}
    print(f"Frames {numbers[0]:04d} through {numbers[-1]:04d}")
    for mode, sequence in frames.items():
        report[mode] = {}
        print(f"{mode}  |  consecutive relative MAD %  |  average %  |  pixels changing > 0.1 stop %")
        for region, (rows, cols) in REGIONS.items():
            row = measure(sequence[:, rows, cols])
            report[mode][region] = row
            pairs = " ".join(f"{p['relative_mad_pct']:7.4f}" for p in row["pairs"])
            avg = row["average"]
            print(f"{region:6} {pairs}  {avg['relative_mad_pct']:8.4f}  {avg['over_tenth_stop_pct']:8.4f}")

    if "after" in frames:
        report["change"] = {}
        print("region  |  variation reduction %  |  median edge retention %  |  brightness change %")
        for region, (rows, cols) in REGIONS.items():
            before = report["before"][region]["average"]["relative_mad_pct"]
            after = report["after"][region]["average"]["relative_mad_pct"]
            metrics = compare(frames["before"][:, rows, cols], frames["after"][:, rows, cols])
            metrics["reduction_pct"] = 100 * (1 - after / before) if before else None
            report["change"][region] = metrics
            columns = ("reduction_pct", "median_edge_retention_pct", "mean_brightness_change_pct")
            values = [metrics[k] for k in columns]
            print(f"{region:6}", " ".join("     n/a" if v is None else f"{v:8.4f}" for v in values))
    if args.output:
        args.output.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n")


if __name__ == "__main__":
    main()
