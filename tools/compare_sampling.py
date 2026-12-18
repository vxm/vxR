"""Compare the Garden Court runs in README.md. Requires NumPy and Pillow."""
from pathlib import Path
import json
import numpy as np
from PIL import Image

root = Path("images/adaptive")
names = ("fixed", "variable", "reference")
runs = {name: json.loads((root / f"{name}.json").read_text()) for name in names}
for info in runs.values():
    if not info["checks"]["all_ok"] or info["build"]["fast_math"]:
        raise ValueError("Failed renderer checks or unsafe math settings")
    for key in ("width", "height", "threads", "accel", "ray_depth"):
        if info["config"][key] != runs["fixed"]["config"][key]:
            raise ValueError(f"Mismatched {key}")
    if info["scene"]["fnv1a64"] != runs["fixed"]["scene"]["fnv1a64"]:
        raise ValueError("Different scenes")
if runs["reference"]["config"]["seed"] in [runs[n]["config"]["seed"] for n in names[:2]]:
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
    diff = linear(name) - ref
    row["linear_mae"] = float(np.mean(np.abs(diff)))
    row["linear_rmse"] = float(np.sqrt(np.mean(diff ** 2)))
    del diff
    diff = display(name) - rgb
    row["display_mae_255"] = float(np.mean(np.abs(diff)))
    row["display_psnr_db"] = float(10 * np.log10(255**2 / np.mean(diff ** 2)))
    row["display_p99_255"] = float(np.percentile(np.abs(diff), 99))
    del diff
print(json.dumps(result, indent=2))
