"""Report material differences, not errors against a reference. Requires NumPy."""
import json
from pathlib import Path

import numpy as np

root = Path("images/adaptive")
scenes = [Path(f"scenes/garden_harvest{suffix}.vx").read_text() for suffix in ("", "_rough")]
if scenes[0].replace("diffuseSigma = 0\n", "diffuseSigma = 0.58\n") != scenes[1]:
    raise ValueError("The scene pair differs beyond clay diffuse roughness")

rows = {}
# The core sits inside the pomegranate silhouette, below the crown.
patch = np.s_[1900:2020, 2125:2245]
for name in ("lambert", "oren"):
    stats = json.loads((root / f"{name}.json").read_text())
    if not stats["checks"]["all_ok"] or stats["build"]["fast_math"]:
        raise ValueError("Renderer checks or precision failed")
    if name == "lambert":
        baseline = stats["config"]
    for key in ("width", "height", "seed", "threads", "accel", "ray_depth", "split_glass", "caustics", "manifold"):
        if stats["config"][key] != baseline[key]:
            raise ValueError(f"Settings differ for {key}")
    raw = np.load(root / f"{name}.npy", mmap_mode="r")
    if raw.dtype != np.float64 or raw.shape != (2160, 3840, 3) or not np.isfinite(raw).all():
        raise ValueError("Expected finite 4K float64 RGB")
    if stats["counters"]["ray_primary"] != 3840*2160*192:
        raise ValueError("Expected 192 samples per pixel")
    rows[name] = dict(seconds=stats["timings_sec"]["total"],
                      core_linear_rgb=raw[patch].mean(axis=(0, 1)).tolist(),
                      core_luminance=float(np.mean(raw[patch] @ [0.2126, 0.7152, 0.0722])))
rows["luminance_change_percent"] = 100*(rows["oren"]["core_luminance"]/rows["lambert"]["core_luminance"]-1)
print(json.dumps(rows, indent=2))
