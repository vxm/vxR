"""Measure the matched Sun Court renders and isolate indirect RGB64 radiance."""
import argparse
import json
import re
from pathlib import Path

import numpy as np


OUT = Path("images/brutalist")
Y = np.array([.2126729, .7151522, .0721750])
# Same half-open row and column ranges as the original daylight study, scaled by six.
PATCHES = {"frame": np.s_[:, :], "face": np.s_[594:720, 2358:2466],
           "below_ribs": np.s_[996:1128, 2406:2598], "step": np.s_[1320:1440, 2094:2232]}


def load(name, depth=10, samples=256, scene=None):
    path = OUT / (name + "-4k")
    info = json.loads(path.with_suffix(".json").read_text())
    cfg = info["config"]
    expected = dict(width=3840, height=2160, pixel_samples=samples, seed=271828, ray_depth=depth)
    if (any(cfg[k] != v for k, v in expected.items()) or info["build"]["fast_math"]
            or not info["checks"]["all_ok"] or info["counters"]["ray_primary"] != 3840*2160*samples
            or Path(info["scene"]["path"]).name != (scene or ("roof" if name == "roof-10" else name)) + ".vx"):
        raise ValueError(f"Unexpected render settings or failed checks for {name}")
    raw = np.load(path.with_suffix(".npy"), mmap_mode="r")
    if raw.shape != (2160, 3840, 3) or raw.dtype != np.float64 or not np.isfinite(raw).all():
        raise ValueError(f"Expected finite RGB64 data for {name}")
    return raw, info


def heat_scenes():
    """Keep both tests in RGB so the only optical difference is the air gradient."""
    source = Path("scenes/brutalist/heat.vx")
    asset = r'((?:filePath|imagePath|lensFile|albedoMap|roughnessMap) = ")([^"]+)"'
    text = re.sub(asset, lambda m: m[1] + str((source.parent / m[2]).resolve()) + '"', source.read_text())
    if text.count("spectralTransport = 1") != 1 or text.count("surfaceC = 55") != 1:
        raise ValueError("Expected the spectral Sun Court heat study")
    hot = text.replace("spectralTransport = 1", "spectralTransport = 0")
    return {"cool10": hot.replace("surfaceC = 55", "surfaceC = 28"), "hot10": hot}


def verify_rendered_scene(info, path):
    # Match PerfStats::fnv1aFile, including its project-specific initial value.
    fingerprint = 1469598103934665603
    for byte in path.read_bytes():
        fingerprint = ((fingerprint ^ byte) * 1099511628211) & 0xffffffffffffffff
    if info["scene"]["fnv1a64"] != f"{fingerprint:016x}":
        raise ValueError(f"The render used a different version of {path}")


def heat_test(prepare):
    directory = OUT / "heat"
    for name, expected in heat_scenes().items():
        path = directory / (name + ".vx")
        if prepare and not path.exists():
            directory.mkdir(parents=True, exist_ok=True)
            with path.open("x") as out:
                out.write(expected)
        if path.read_text() != expected:
            raise ValueError(f"Unmatched test scene {path}")
    if prepare:
        return
    from PIL import Image

    a, first = load("heat/ambient", samples=2, scene="cool10")
    b, second = load("heat/heated", samples=2, scene="hot10")
    verify_rendered_scene(first, directory / "cool10.vx")
    verify_rendered_scene(second, directory / "hot10.vx")
    if (first["build"] != second["build"] or first["config"] != second["config"] or
            first["counters"]["lens_blocked"] != second["counters"]["lens_blocked"]):
        raise ValueError("Different build settings, ray budgets or lens sample counts")

    def png(name):
        with Image.open(directory / f"{name}-4k.png") as image:
            if image.size != (3840, 2160):
                raise ValueError("Expected 4K display images")
            return np.asarray(image.convert("RGB"), dtype=np.int16)

    codes = np.abs(png("heated") - png("ambient")).max(axis=2)
    delta = (b - a) @ Y
    results = {"render_seconds": [run["timings_sec"]["render_wall"] for run in (first, second)]}
    for name, rect in {"frame": np.s_[:, :], "stairs": np.s_[170:640, 1800:2600],
                       "dune_and_shadow": np.s_[990:2070, 2480:3344]}.items():
        d = delta[rect]
        results[name] = dict(ambient_Y=float(a[rect].mean(axis=(0, 1)) @ Y),
                             heated_Y=float(b[rect].mean(axis=(0, 1)) @ Y),
                             mean_delta_Y=float(d.mean()), mean_abs_delta_Y=float(np.abs(d).mean()),
                             p99_abs_delta_Y=float(np.percentile(np.abs(d), 99)),
                             png_within_one_code=float(np.mean(codes[rect] <= 1)))
    print(json.dumps(results, indent=2))


def scree_test():
    """Report the high-energy tail before denoising, without changing any pixel."""
    raw, info = load("heat/scree", samples=2, scene="scree-bank-rgb")
    verify_rendered_scene(info, Path(info["scene"]["path"]))
    values = raw @ Y
    total = values.sum()
    if total <= 0 or not np.isfinite(total):
        raise ValueError("Expected positive total luminance for the sunlit scene")
    bright = values > 100
    largest = np.argpartition(values.ravel(), -5)[-5:]
    peaks = []
    for index in largest[np.argsort(values.ravel()[largest])[::-1]]:
        y, x = divmod(int(index), values.shape[1])
        peaks.append(dict(x=x, y=y, Y=float(values[y, x])))
    return dict(render_seconds=info["timings_sec"]["render_wall"], median_Y=float(np.median(values)),
                pixels_above_100=int(bright.sum()), fraction_of_Y_above_100=float(values[bright].sum()/total),
                brightest_pixels=peaks)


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
    mode.add_argument("--prepare-heat", action="store_true", help="Write matched RGB scene files only")
    mode.add_argument("--heat", action="store_true", help="Compare the two heated-air tests (requires Pillow)")
    mode.add_argument("--scree", action="store_true", help="Inspect the raw luminance extremes in the lower 4K view")
    args = parser.parse_args()
    if args.scree:
        print(json.dumps(scree_test(), indent=2))
        return
    if args.prepare_heat or args.heat:
        heat_test(args.prepare_heat)
        return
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
