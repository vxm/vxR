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


def load(name, depth=10):
    path = OUT / (name + "-4k")
    info = json.loads(path.with_suffix(".json").read_text())
    cfg = info["config"]
    expected = dict(width=3840, height=2160, pixel_samples=256, seed=271828, ray_depth=depth)
    if (any(cfg[k] != v for k, v in expected.items()) or info["build"]["fast_math"]
            or not info["checks"]["all_ok"] or info["counters"]["ray_primary"] != 3840*2160*256
            or Path(info["scene"]["path"]).name != ("roof" if name == "roof-10" else name) + ".vx"):
        raise ValueError(f"Unexpected render settings or failed checks for {name}")
    raw = np.load(path.with_suffix(".npy"), mmap_mode="r")
    if raw.shape != (2160, 3840, 3) or raw.dtype != np.float64 or not np.isfinite(raw).all():
        raise ValueError(f"Expected finite RGB64 data for {name}")
    return raw, info


def compare_depths():
    """Compare two fresh, matched runs. Count visible changes on the actual PNGs."""
    from PIL import Image

    a, first = load("roof-10", 10)
    b, second = load("roof-20", 20)
    if (first["build"] != second["build"] or
            dict(first["config"], ray_depth=20) != second["config"] or
            first["counters"]["lens_blocked"] != second["counters"]["lens_blocked"]):
        raise ValueError("Mismatched renderer, settings or lens sample counts")
    extra = b - a
    if extra.min() < -1e-12:
        raise ValueError("Negative depth contribution. Check scene assets, seed and --rng path")

    def png(depth):
        with Image.open(OUT / f"roof-{depth}-4k.png") as image:
            if image.size != (3840, 2160):
                raise ValueError("Expected native 4K display images")
            return np.asarray(image.convert("RGB"), dtype=np.int16)

    codes = np.abs(png(20) - png(10)).max(axis=2)
    result = {"timings": {}, "patches": {}}
    for run in (first, second):
        proc = run["process"]
        result["timings"][run["config"]["ray_depth"]] = {
            "total_sec": run["timings_sec"]["total"],
            "render_sec": run["timings_sec"]["render_wall"],
            "cpu_sec": proc["user_cpu_sec"] + proc["sys_cpu_sec"],
            "rays": run["derived"]["rays_total"]}
    for name, rect in PATCHES.items():
        # Subtract before reduction to retain even very small contributions.
        start = float(a[rect].mean(axis=(0, 1)) @ Y)
        gain = float(extra[rect].mean(axis=(0, 1)) @ Y)
        result["patches"][name] = {
            "depth10": start, "depth20": float(b[rect].mean(axis=(0, 1)) @ Y),
            "added_luminance": gain, "gain_percent": 100*gain/start if start else None,
            "png_pixels": codes[rect].size, "png_changed": int(np.count_nonzero(codes[rect])),
            "png_max_channel_difference": int(codes[rect].max())}
    return result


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
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--save-indirect", action="store_true",
                      help="Write the raw difference and a filmic PNG (requires Pillow)")
    mode.add_argument("--depths", action="store_true",
                      help="Compare depth 10 and 20 timings, RGB64 light and display pixels (requires Pillow)")
    args = parser.parse_args()
    if args.depths:
        print(json.dumps(compare_depths(), indent=2))
        return
    runs = {name: load(name, 0 if name == "roof-direct" else 10)
            for name in ("aged", "measured", "roof-direct", "roof")}
    if len({info["counters"]["lens_blocked"] for _, info in runs.values()}) != 1:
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
