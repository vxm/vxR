"""Compare registered, unfiltered RGB64 Garden renders using their JSON stats."""
from argparse import ArgumentParser
import json
from pathlib import Path

import numpy as np


# Windows in the 640 x 360 scout, exclusive right and bottom. Keep the
# bright floor and the clock out of the dim subjects' windows.
WINDOWS = {
    "frame": (0, 0, 640, 360),
    "bunny_body": (307, 177, 378, 226),
    "glass_center": (403, 209, 455, 248),
    "venus_torso": (144, 78, 176, 130),
    "dogs": (312, 298, 366, 332),
    "tiger": (47, 301, 162, 338),
    "copper_head": (508, 149, 598, 274),
    "fence": (207, 155, 248, 236),
}


def read(path):
    stats = json.loads(path.with_suffix(".json").read_text())
    cfg, counters = stats["config"], stats["counters"]
    width, height = cfg["width"], cfg["height"]
    if width * 9 != height * 16 or width < 640:
        raise ValueError(f"Expected the 16:9 Garden camera at 640 x 360 or higher in {path}")
    if not stats["checks"]["all_ok"] or stats["build"]["fast_math"]:
        raise ValueError(f"Precision or renderer checks failed in {path}")
    if counters["ray_primary"] != width * height * cfg["pixel_samples"] or counters["dome_lookups"]:
        raise ValueError(f"Unexpected sampling budget or sky lighting in {path}")
    data = np.load(path, mmap_mode="r", allow_pickle=False)
    if data.shape != (height, width, 3) or data.dtype != np.float64 or not np.isfinite(data).all():
        raise ValueError(f"Expected finite binary64 RGB in {path}")
    # Compare raw linear light. No denoising, shoulder, gamma or clipping.
    y = data @ np.array([0.2126729, 0.7151522, 0.0721750])
    return stats, y


def compare(paths):
    baseline = None
    for path in paths:
        stats, y = read(path)
        cfg = stats["config"]
        if baseline is None:
            baseline, reference = y, cfg
        for key in ("width", "height", "pixel_samples", "seed", "accel",
                    "split_glass", "caustics", "manifold"):
            if cfg[key] != reference[key]:
                raise ValueError(f"{key} differs for {path}")
        row = dict(file=str(path), depth=cfg["ray_depth"], spp=cfg["pixel_samples"],
                   render_sec=stats["timings_sec"]["render_wall"],
                   cpu_sec=stats["process"]["user_cpu_sec"], windows={})
        for name, rect in WINDOWS.items():
            x0, y0, x1, y1 = (round(v * y.shape[1] / 640) for v in rect)
            crop = np.s_[y0:y1, x0:x1]
            a, b = baseline[crop], y[crop]
            initial, final = float(a.mean()), float(b.mean())
            row["windows"][name] = dict(
                mean=final, median=float(np.median(b)), mean_delta=final-initial,
                mean_change_pct=100 * (final/initial - 1) if initial else None,
                mean_abs_delta=float(np.abs(b-a).mean()))
        yield row


if __name__ == "__main__":
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("frames", nargs="+", type=Path,
                        help="NPY files with same-stem stats. First frame is the reference.")
    print(json.dumps(list(compare(parser.parse_args().frames)), indent=2, allow_nan=False))
