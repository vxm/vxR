"""Compare the Garden Court runs in README.md. Requires NumPy and Pillow."""
from pathlib import Path
import argparse
import json
import numpy as np
from PIL import Image

root = Path("images/adaptive")
parser = argparse.ArgumentParser(description=__doc__)
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--indirect", action="store_true", help="Compare fixed and split glass renders")
mode.add_argument("--highlights", action="store_true", help="Compare the old and new adaptive runs to a fresh fixed render")
mode.add_argument("--caustics", action="store_true", help="Compare glass targeting on Garden Relief")
mode.add_argument("--manifold", action="store_true", help="Compare sphere cone and manifold proposals")
args = parser.parse_args()
targeted = args.indirect or args.caustics or args.manifold
highlights = args.highlights
names = ("control", "previous", "guarded", "reference") if highlights else ("fixed", "variable", "reference")
if args.indirect:
    names = ("control", "split", "reference")
if args.caustics:
    names = ("relief", "caustic", "relief_ref")
if args.manifold:
    names = ("caustic", "manifold", "relief_ref")
reference = names[-1]
runs = {name: json.loads((root / f"{name}.json").read_text()) for name in names}
if targeted:
    a, b = (runs[n] for n in names[:2])
    if args.manifold:
        if (not all(run["config"]["split_glass"] for run in runs.values())
                or not all(run["config"]["caustics"] for run in (a, b))
                or a["config"].get("manifold") or not b["config"]["manifold"]
                or runs[reference]["config"].get("caustics")):
            raise ValueError("Expected cone control, manifold test and independent split reference")
    elif args.caustics:
        if (not all(run["config"]["split_glass"] for run in runs.values())
                or a["config"].get("caustics") or not b["config"]["caustics"]
                or runs[reference]["config"].get("caustics")):
            raise ValueError("Expected split glass throughout and targeting only in the test run")
    elif a["config"].get("split_glass") or not b["config"]["split_glass"]:
        raise ValueError("Expected a baseline and split glass run")
    if a["counters"]["ray_primary"] != b["counters"]["ray_primary"]:
        raise ValueError("Different primary ray budgets")
for info in runs.values():
    if not info["checks"]["all_ok"] or info["build"]["fast_math"]:
        raise ValueError("Failed renderer checks or unsafe math settings")
    for key in ("width", "height", "threads", "accel", "ray_depth"):
        if info["config"][key] != runs[names[0]]["config"][key]:
            raise ValueError(f"Mismatched {key}")
    if info["scene"]["fnv1a64"] != runs[names[0]]["scene"]["fnv1a64"]:
        raise ValueError("Different scenes")
if runs[reference]["config"]["seed"] in [runs[n]["config"]["seed"] for n in names[:-1]]:
    raise ValueError("Use an independent reference seed")

def linear(name):
    data = np.load(root / f"{name}.npy", mmap_mode="r")
    if data.dtype != np.float64 or not np.isfinite(data).all():
        raise ValueError(f"Invalid RGB64 file for {name}")
    return data

def display(name):
    with Image.open(root / f"{name}.png") as im:
        return np.asarray(im.convert("RGB"), dtype=np.float64)

ref = linear(reference)
rgb = display(reference)
result = {}
for name, info in runs.items():
    rays = info["counters"]["ray_primary"]
    row = result[name] = dict(total_sec=info["timings_sec"]["total"],
                              render_sec=info["timings_sec"]["render_wall"],
                              rays=rays, mean_spp=rays / (ref.shape[0] * ref.shape[1]))
    if name == reference:
        continue
    if info["config"]["seed"] != runs[names[0]]["config"]["seed"]:
        raise ValueError("Benchmark seeds must match")
    data = linear(name)
    if data.shape != ref.shape or data.shape != rgb.shape:
        raise ValueError("Mismatched RGB image dimensions")
    diff = data - ref
    row["linear_mae"] = float(np.mean(np.abs(diff)))
    row["linear_rmse"] = float(np.sqrt(np.mean(diff ** 2)))
    if targeted:
        for counter in ("ray_reflection", "ray_refraction"):
            row[counter] = info["counters"][counter]
    if highlights or targeted:
        row["mean_linear_rgb"] = float(np.mean(data))
        row["peak_linear_channel"] = float(data.max())
        row["guarded_pixels"] = info["config"].get("highlight_guard_pixels", 0)
        peak_error = np.max(np.abs(diff), axis=2)
        row["linear_max_channel_error_p999"] = float(np.percentile(peak_error, 99.9))
        row["pixels_above_1_error"] = int(np.count_nonzero(peak_error > 1))
        row["pixels_above_10_error"] = int(np.count_nonzero(peak_error > 10))
        sq = np.sum(diff * diff, axis=2).ravel()
        row["top3_squared_error_fraction"] = float(np.partition(sq, -3)[-3:].sum() / sq.sum()) if sq.any() else 0
        if data.shape == (2160, 3840, 3):
            # Fixed screen region enclosing the glass sphere in Garden Court.
            glass = diff[1180:1580, 2570:3000]
            if targeted:
                glass = diff[1270:1700, 2570:3000]
                row["glass_linear_mae"] = float(np.mean(np.abs(glass)))
                below = diff[1700:1810, 2570:3000]
                row["below_linear_mae"] = float(np.mean(np.abs(below)))
                row["below_linear_rmse"] = float(np.sqrt(np.mean(below ** 2)))
            row["glass_linear_rmse"] = float(np.sqrt(np.mean(glass ** 2)))
        del peak_error, sq
    del diff
    diff = display(name) - rgb
    row["display_mae_255"] = float(np.mean(np.abs(diff)))
    row["display_psnr_db"] = float(10 * np.log10(255**2 / np.mean(diff ** 2)))
    row["display_p99_255"] = float(np.percentile(np.abs(diff), 99))
    del diff
print(json.dumps(result, indent=2))
