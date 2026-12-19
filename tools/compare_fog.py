"""Compare linear RGB64 Garden Harvest fog renders. Requires NumPy."""
import argparse
import json
from pathlib import Path

import numpy as np


ROOT = Path("images/adaptive")
RUNS = {"oren": "harvest_rough", "fog_uniform": "fog_uniform",
        "fog_grid": "fog_grid", "fog_mist": "fog_mist", "fog_bank": "fog_bank"}
# Native 4K windows, half-open y and x coordinates. The wall includes leaf shadows.
REGIONS = {"frame": np.s_[:, :],
           "wall": np.s_[125:725, 2500:3000],
           "fence": np.s_[945:1310, 1220:1490],
           "bunny": np.s_[1015:1330, 1840:2230],
           "pedestal": np.s_[1450:1680, 1630:2400],
           "foreground_clay": np.s_[1900:2020, 2125:2245]}


def scene_hash(data):
    # Same initial value and unsigned overflow as PerfStats::fnv1a64.
    value = 1469598103934665603
    for byte in data:
        value = (value ^ byte) * 1099511628211 & 0xffffffffffffffff
    return value


def measure(name, baseline_config):
    info = json.loads((ROOT / f"{name}.json").read_text())
    if info["build"]["fast_math"] or not info["checks"]["all_ok"]:
        raise ValueError(f"Renderer precision or consistency checks failed for {name}")
    source = Path(f"scenes/garden_{RUNS[name]}.vx").read_bytes()
    clear = Path("scenes/garden_harvest_rough.vx").read_bytes()
    if not source.startswith(clear) or scene_hash(source) != int(info["scene"]["fnv1a64"], 16):
        raise ValueError(f"Different or stale scene for {name}")
    cfg = info["config"]
    for key in ("width", "height", "pixel_samples", "threads", "seed", "accel", "ray_depth",
                "split_glass", "caustics", "manifold"):
        if cfg[key] != baseline_config[key]:
            raise ValueError(f"{name} differs from clear air in {key}")
    if info["counters"]["ray_primary"] != 3840*2160*192:
        raise ValueError(f"Expected 192 samples per pixel in {name}")
    raw = np.load(ROOT / f"{name}.npy", mmap_mode="r")
    if raw.dtype != np.float64 or raw.shape != (2160, 3840, 3) or not np.isfinite(raw).all():
        raise ValueError(f"Expected finite 4K binary64 RGB in {name}")
    row = {"total_sec": info["timings_sec"]["total"],
           "render_sec": info["timings_sec"]["render_wall"],
           "peak_rss_bytes": info["process"]["peak_rss_bytes"],
           "volume_counters": {k: v for k, v in info["counters"].items()
                               if "volume" in k or "medium" in k},
           "regions": {}}
    for region, rect in REGIONS.items():
        rgb = raw[rect].mean(axis=(0, 1))
        row["regions"][region] = {"mean_linear_rgb": rgb.tolist(),
                                  "mean_luminance": float(rgb @ [0.2126, 0.7152, 0.0722])}
    return row


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--absorption-only", action="store_true",
                        help="Compare the two absorption renders to clear air before mist is ready")
    args = parser.parse_args()
    settings = json.loads((ROOT / "oren.json").read_text())["config"]
    results = {}
    for name in RUNS:
        if args.absorption_only and name in ("fog_mist", "fog_bank"):
            continue
        results[name] = row = measure(name, settings)
        for patch, data in row["regions"].items():
            initial = results["oren"]["regions"][patch]["mean_luminance"]
            data["luminance_change_percent"] = 100*(data["mean_luminance"]/initial - 1)
    print(json.dumps(results, indent=2))
