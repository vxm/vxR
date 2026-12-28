"""Validate the 4K engraved Garden passes and score against a separate raw render.

Run from the checkout root. PNGs and tone mapping do not enter the measurements.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np


RGB = (2160, 3840, 3)
Y = np.array([.2126, .7152, .0722])
LAYERS = "diffuse specular transmission engraving subsurface emission volume".split()
WINDOWS = {
    # x, y, width, height. Fixed using the original composition, before scoring.
    "frame": (0, 0, 3840, 2160),
    "glass": (2198, 985, 620, 610),
    "face": (2358, 1195, 114, 112),
    "ear": (2358, 1075, 62, 118),
    "body": (2480, 1250, 150, 150),
    "base": (2300, 1400, 380, 70),
    "tiger": (430, 1140, 355, 230),
    "wax": (1704, 820, 440, 350),
    "amber": (1630, 1770, 420, 244),
}
OUT = Path("images/garden_paths/open")


def read(stem, suffix):
    # Some stems contain a decimal point in the scene name.
    data = np.load(str(stem) + suffix + ".npy", mmap_mode="r")
    if data.shape != RGB or data.dtype != np.float64 or not np.isfinite(data).all():
        raise ValueError(f"Expected finite 4K RGB64 for {stem}{suffix}")
    return data


def stats(stem):
    info = json.loads(Path(str(stem) + ".json").read_text())
    c = info["config"]
    if not info["checks"]["all_ok"] or info["build"]["fast_math"]:
        raise ValueError(f"Failed precision or render checks for {stem}")
    if (c["height"], c["width"]) != RGB[:2] or not c["split_glass"] or c["ray_depth"] != 16:
        raise ValueError(f"Unexpected Garden settings for {stem}")
    return dict(config=c, scene=info["scene"], timing=info["timings_sec"],
                primary=info["counters"]["ray_primary"], peak_gib=info["process"]["peak_rss_bytes"]/2**30)


def region(a, rect):
    x, y, w, h = rect
    return a[y:y+h, x:x+w]


def verify(stem, raw):
    # Neumaier sum in the same layer order as LightPathFilm. Preserve both
    # the original single-estimator master and the re-summed raw image.
    total = np.zeros(RGB)
    correction = np.zeros(RGB)
    means = {}
    for name in LAYERS:
        plane = read(stem, "." + name)
        means[name] = {k: float((region(plane, rect) @ Y).mean()) for k, rect in WINDOWS.items()}
        for row in range(0, RGB[0], 64):
            block = np.s_[row:row+64]
            a, b = total[block], plane[block]
            s = a + b
            correction[block] += np.where(np.abs(a) >= np.abs(b), (a-s)+b, (b-s)+a)
            total[block] = s
    total += correction
    if not np.allclose(total, raw, rtol=5e-13, atol=1e-13):
        raise ValueError(f"Unfiltered paths fail reconstruction for {stem}")
    np.save(str(stem) + ".raw-sum.npy", total)
    return dict(max_rgb_residual=float(np.abs(total-raw).max()), layer_mean_y=means)


def score(candidate, reference):
    result = {}
    for key, rect in WINDOWS.items():
        a, b = region(candidate, rect), region(reference, rect)
        diff = np.abs(a-b)
        # Keep bright outliers in the linear errors. Also report an exposure
        # metric with a floor to avoid unbounded log errors near black.
        stops = np.abs(np.log2((np.maximum(a, 0)+.02)/(np.maximum(b, 0)+.02)))
        sq = (diff*diff).ravel()
        result[key] = dict(mean_y=float(a.mean()), mae=float(diff.mean()),
                           rmse=float(np.sqrt(sq.mean())), p99=float(np.quantile(diff, .99)),
                           mae_stops=float(stops.mean()),
                           top3_squared_fraction=float(np.partition(sq, -3)[-3:].sum()/sq.sum())
                           if sq.any() else 0.)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, default=OUT / "combined-192-4k")
    parser.add_argument("--paths", type=Path, default=OUT / "paths-192-4k")
    parser.add_argument("--reference", type=Path, default=OUT / "reference-2048-4k")
    parser.add_argument("--hero", type=Path, help="Optional 4K result with extra crystal samples")
    parser.add_argument("--output", type=Path, default=OUT / "metrics.json")
    args = parser.parse_args()
    runs = dict(baseline=args.baseline, paths=args.paths, reference=args.reference)
    if args.hero:
        runs["hero"] = args.hero
    info = {k: stats(p) for k, p in runs.items()}
    configs = {k: v["config"] for k, v in info.items()}
    if len({run["scene"]["fnv1a64"] for run in info.values()}) != 1:
        raise ValueError("The Garden composition changed between runs")
    for key in ("pixel_samples", "seed", "accel", "caustics", "manifold"):
        if configs["baseline"][key] != configs["paths"][key]:
            raise ValueError(f"Different {key} in the matched pair")
    if (configs["reference"]["seed"] == configs["paths"]["seed"] or
            configs["reference"]["pixel_samples"] <= configs["paths"]["pixel_samples"]):
        raise ValueError("Use a higher-sample independent reference")
    frames = {k: read(p, "") for k, p in runs.items()}
    if not np.array_equal(frames["baseline"], frames["paths"]):
        raise ValueError("The two 192-sample masters differ")
    reference = frames["reference"] @ Y
    metrics = {"raw": score(frames["paths"] @ Y, reference)}
    # Decode float32 EXRs with the same TinyEXR helper used by the dolly tests.
    with tempfile.TemporaryDirectory() as tmp:
        reader = Path(tmp) / "exr_luminance"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-pthread",
                        "-fno-fast-math", "-ffp-contract=off", "-Ithird_party/tinyexr",
                        "tools/exr_luminance.cpp", "source/tinyexr_impl.cpp", "-lz", "-o", reader], check=True)
        for k, stem in runs.items():
            exr = subprocess.check_output([reader, str(stem) + ".exr"])
            y = np.frombuffer(exr, dtype=np.float64).reshape(RGB[:2])
            if k == "reference":
                export = frames[k]
            elif k in ("paths", "hero"):
                info[k].update(verify(stem, frames[k]))
                export = read(stem, ".reconstructed")
                if k == "hero":
                    metrics["hero_raw"] = score(frames[k] @ Y, reference)
            else:
                export = None
            if export is not None:
                np.testing.assert_allclose(y, export.astype(np.float32) @ Y, rtol=1e-12, atol=1e-13)
            if k != "reference":
                metrics[k] = score(y, reference)
    report = dict(windows_xywh=WINDOWS, runs=info, equal_raw_192=True, linear_luminance=metrics)
    args.output.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n")
    for key in ("frame", "glass", "face", "ear", "body", "base"):
        print(key, " / ".join(f"{k} {m[key]['mae']:.6g}" for k, m in metrics.items()))


if __name__ == "__main__":
    main()
