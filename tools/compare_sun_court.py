"""Measure the matched Sun Court renders and isolate indirect RGB64 radiance."""
import argparse
import json
from pathlib import Path

import numpy as np


OUT = Path("images/brutalist")
Y = np.array([.2126729, .7151522, .0721750])
# Same half-open row and column ranges as the original daylight study, scaled by six.
PATCHES = {"frame": np.s_[:, :], "face": np.s_[594:720, 2358:2466],
           "below_ribs": np.s_[996:1128, 2406:2598], "step": np.s_[1320:1440, 2094:2232]}


def load(name):
    path = OUT / (name + "-4k")
    info = json.loads(path.with_suffix(".json").read_text())
    cfg = info["config"]
    expected = dict(width=3840, height=2160, pixel_samples=256, seed=271828,
                    ray_depth=0 if name == "roof-direct" else 10)
    if (any(cfg[k] != v for k, v in expected.items()) or info["build"]["fast_math"]
            or not info["checks"]["all_ok"] or info["counters"]["ray_primary"] != 3840*2160*256
            or Path(info["scene"]["path"]).name != name + ".vx"):
        raise ValueError(f"Unexpected render settings or failed checks for {name}")
    raw = np.load(path.with_suffix(".npy"), mmap_mode="r")
    if raw.shape != (2160, 3840, 3) or raw.dtype != np.float64 or not np.isfinite(raw).all():
        raise ValueError(f"Expected finite RGB64 data for {name}")
    return raw, info["counters"]["lens_blocked"]


def display(raw):
    # MathUtils::displayColor with unchanged exposure. Work in strips.
    pixels = np.empty(raw.shape, dtype=np.uint8)
    for y in range(0, len(raw), 64):
        rgb = np.maximum(raw[y:y+64], 0)
        lum = (rgb @ Y)[..., None]
        mapped = np.minimum(1, lum*(2.51*lum+.03)/(lum*(2.43*lum+.59)+.14))
        scale = np.divide(mapped, lum, out=np.zeros_like(lum), where=lum > 1e-12)
        c = np.minimum(1, rgb*scale)
        encoded = np.where(c <= .0031308, 12.92*c, 1.055*c**(1/2.4)-.055)
        pixels[y:y+64] = np.rint(255*encoded).astype(np.uint8)
    return pixels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--save-indirect", action="store_true",
                        help="Write the raw difference and a filmic PNG (requires Pillow)")
    args = parser.parse_args()
    runs = {name: load(name) for name in ("aged", "measured", "roof-direct", "roof")}
    if len({blocked for _, blocked in runs.values()}) != 1:
        raise ValueError("Camera sample counts differ")
    indirect = runs["roof"][0] - runs["roof-direct"][0]
    # With matched path-addressed samples all first-hit contributions cancel.
    if indirect.min() < -1e-12:
        raise ValueError("Negative indirect light. Check that both roof runs used --rng path and identical assets")
    result = {}
    for name, rect in PATCHES.items():
        patch = {k: float(raw[rect].mean(axis=(0, 1)) @ Y) for k, (raw, _) in runs.items()}
        patch["indirect"] = float(indirect[rect].mean(axis=(0, 1)) @ Y)
        patch["indirect_fraction"] = patch["indirect"] / patch["roof"] if patch["roof"] > 0 else None
        result[name] = patch
    print(json.dumps(result, indent=2))
    if args.save_indirect:
        from PIL import Image
        np.save(OUT / "roof-indirect-4k.npy", indirect)
        Image.fromarray(display(indirect)).save(OUT / "roof-indirect-4k.png")


if __name__ == "__main__":
    main()
