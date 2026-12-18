"""Compare the Garden Court runs in README.md. Requires NumPy and Pillow."""
from pathlib import Path
import argparse
import json
import numpy as np
from PIL import Image

root = Path("images/adaptive")
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--highlights", action="store_true", help="Compare the old and new adaptive runs to a fresh fixed render")
highlights = parser.parse_args().highlights
names = ("control", "previous", "guarded", "reference") if highlights else ("fixed", "variable", "reference")
runs = {name: json.loads((root / f"{name}.json").read_text()) for name in names}
for info in runs.values():
    if not info["checks"]["all_ok"] or info["build"]["fast_math"]:
        raise ValueError("Failed renderer checks or unsafe math settings")
    for key in ("width", "height", "threads", "accel", "ray_depth"):
        if info["config"][key] != runs[names[0]]["config"][key]:
            raise ValueError(f"Mismatched {key}")
    if info["scene"]["fnv1a64"] != runs[names[0]]["scene"]["fnv1a64"]:
        raise ValueError("Different scenes")
if runs["reference"]["config"]["seed"] in [runs[n]["config"]["seed"] for n in names[:-1]]:
    raise ValueError("Use an independent reference seed")

def linear(name):
    data = np.load(root / f"{name}.npy", mmap_mode="r")
    if data.dtype != np.float64 or not np.isfinite(data).all():
        raise ValueError(f"Invalid RGB64 file for {name}")
    return data

def display(name):
    with Image.open(root / f"{name}.png") as im:
        return np.asarray(im.convert("RGB"), dtype=np.float64)

ref = linear("reference")
rgb = display("reference")
result = {}
for name, info in runs.items():
    rays = info["counters"]["ray_primary"]
    row = result[name] = dict(total_sec=info["timings_sec"]["total"],
                              render_sec=info["timings_sec"]["render_wall"],
                              rays=rays, mean_spp=rays / (ref.shape[0] * ref.shape[1]))
    if name == "reference":
        continue
    if info["config"]["seed"] != runs[names[0]]["config"]["seed"]:
        raise ValueError("Benchmark seeds must match")
    data = linear(name)
    if data.shape != ref.shape or data.shape != rgb.shape:
        raise ValueError("Mismatched RGB image dimensions")
    diff = data - ref
    row["linear_mae"] = float(np.mean(np.abs(diff)))
    row["linear_rmse"] = float(np.sqrt(np.mean(diff ** 2)))
    if highlights:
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
            row["glass_linear_rmse"] = float(np.sqrt(np.mean(glass ** 2)))
        del peak_error, sq
    del diff
    diff = display(name) - rgb
    row["display_mae_255"] = float(np.mean(np.abs(diff)))
    row["display_psnr_db"] = float(10 * np.log10(255**2 / np.mean(diff ** 2)))
    row["display_p99_255"] = float(np.percentile(np.abs(diff), 99))
    del diff
print(json.dumps(result, indent=2))
