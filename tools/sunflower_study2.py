#!/usr/bin/env python3
"""Second sunflower cave study. One process, sequential renders, denoiser on.

Statues are seated on the voxel floor by the renderer. This script only
raises the cave floor into the range under the bases and turns the analytic
floor off. It does not overwrite sunflower_study/.
"""

import argparse
import re
import subprocess
import sys
import time
from pathlib import Path

BASE = Path(
    "/private/var/folders/mv/4v3pzq4s6v556l2y6dxt9l7h0000gn/T/opencode/vxdemo/hdri_sunflowers.vx"
)
OUT = Path(
    "/private/var/folders/mv/4v3pzq4s6v556l2y6dxt9l7h0000gn/T/opencode/vxdemo/sunflower_study2"
)
VXR = Path("/Users/mblanc/Documents/GitHub/vxR/build/release/vxR")

HDRI = Path("/Users/mblanc/Documents/HDRI")
EXPORT = Path("/Users/mblanc/Documents/r-export")

ROOM_MIN = "-2.4 -0.50 -2.9"
ROOM_MAX = "4.2 1.55 3.9"
MOUTH = "-4.6 0.15 -4.6"
FLOOR_Y = -0.50

SKIES = {
    "sunflowers": EXPORT / "sunflowers_puresky_8k.exr",
    "fairway": EXPORT / "sunset_fairway_8k.exr",
    "qwantani": EXPORT / "qwantani_sunset_puresky_16k.exr",
    "kloofendal": EXPORT / "kloofendal_48d_partly_cloudy_puresky_16k.exr",
    "citrus": EXPORT / "citrus_orchard_road_puresky_4k.exr",
    "overcast": EXPORT / "overcast_soil_puresky_4k.exr",
    "pretoria": EXPORT / "pretoria_gardens_4k.exr",
    "suburban": EXPORT / "suburban_soccer_park_4k.exr",
    "lakeside": HDRI / "lakeside_sunrise_4k.exr",
    "pink": HDRI / "pink_sunrise_4k.exr",
    "night": HDRI / "rogland_clear_night_4k.exr",
    "tucker": HDRI / "tucker_wreck_8k.exr",
    "umhlanga": HDRI / "umhlanga_sunrise_4k.exr",
}


def split_scene(text):
    marks = list(re.finditer(r"(?m)^node\n\{", text))
    if not marks:
        raise SystemExit("base scene has no nodes")
    header = text[: marks[0].start()]
    nodes = []
    for i, mark in enumerate(marks):
        end = marks[i + 1].start() if i + 1 < len(marks) else len(text)
        nodes.append(text[mark.start() : end])
    return header, nodes


def node_name(chunk):
    match = re.search(r'name = "([^"]+)"', chunk)
    return match.group(1) if match else ""


def set_attr(chunk, key, value):
    pattern = re.compile(rf"^(\s*{re.escape(key)}\s*=\s*).*$", re.M)
    if pattern.search(chunk):
        return pattern.sub(rf"\g<1>{value}", chunk, count=1)
    return re.sub(r"\n\}\s*$", f"\n    {key} = {value}\n}}\n", chunk, count=1)


def cave_node(spec):
    noise = ""
    if "noiseScale" in spec:
        noise = (
            f"    noiseScale = {spec['noiseScale']}\n"
            f"    noiseCarve = {spec.get('noiseCarve', 0.32)}\n"
            f"    noiseAdd = {spec.get('noiseAdd', 0.78)}\n"
        )
    return (
        "node\n"
        "{\n"
        'name = "grid"\n'
        'type = "vxGrid"\n'
        'active = "true"\n'
        f"    transform = [1 0 0 0 0 1 0 0 0 0 1 0 {spec['origin']} 1]\n"
        f"    resolution = {spec['resolution']}\n"
        f"    size = {float(spec['size']):.1f}\n"
        f"    color = {spec['color']}\n"
        '    shader = "shader_voxel"\n'
        '    fill = "cave"\n'
        f"    roomMin = {spec.get('roomMin', ROOM_MIN)}\n"
        f"    roomMax = {spec.get('roomMax', ROOM_MAX)}\n"
        f"    mouth = {spec.get('mouth', MOUTH)}\n"
        f"    mouthRadius = {spec['mouthRadius']}\n"
        f"    skylightRadius = {float(spec.get('skylight', 12)):.1f}\n"
        f"    floorY = {float(spec.get('floorY', FLOOR_Y)):.3f}\n"
        + noise
        + "}\n\n"
    )


def build_scene(base_text, spec):
    header, nodes = split_scene(base_text)
    written = [header]
    for chunk in nodes:
        name = node_name(chunk)
        if name == "renderSettings_0_low":
            chunk = set_attr(chunk, "rayDepth", spec["rayDepth"])
        elif name == "persp":
            for key, value in spec.get("camera", {}).items():
                chunk = set_attr(chunk, key, value)
        elif name == "image_1":
            for key, value in spec.get("image", {}).items():
                chunk = set_attr(chunk, key, value)
        elif name == "dome":
            for key, value in spec.get("dome", {}).items():
                chunk = set_attr(chunk, key, value)
        elif name == "shader_voxel":
            for key, value in spec.get("shader_voxel", {}).items():
                chunk = set_attr(chunk, key, value)
        elif name == "floor":
            chunk = set_attr(chunk, "active", '"false"')
        elif name == "grid":
            chunk = cave_node(spec["cave"])
        written.append(chunk)
    return "".join(written)


def sky(name):
    path = SKIES[name]
    return {
        "imagePath": f'"{path}"',
        "gamma": 1.0,
        "gain": 0.0,
    }


def cam(focal, lens=0.0, focus=5.0):
    camera = {
        "focalLength": focal,
        "lensSize": lens,
        "pixelRadius": 0.0,
    }
    if lens:
        camera["focusDistance"] = focus
    return camera


def cave(resolution, color, mouth, noise=None, gloss=False):
    spec = {
        "resolution": resolution,
        "size": 13,
        "origin": "0 0.25 0",
        "color": color,
        "mouthRadius": mouth,
        "roomMin": ROOM_MIN,
        "roomMax": ROOM_MAX,
        "mouth": MOUTH,
        "floorY": FLOOR_Y,
        "skylight": 12,
    }
    if noise:
        spec["noiseScale"], spec["noiseCarve"], spec["noiseAdd"] = noise
    return spec


def gloss():
    return {
        "reflectionCoefficent": 0.16,
        "diffuseCoeficent": 0.72,
        "giCoeficent": 0.4,
    }


# Resolutions 96, 160, 256 and 384 all appear. Every HDRI sky and the
# r-export skies are used at least once. Ray depth is 4, 9 or 14.
VARIATIONS = [
    {
        "name": "res96_sunflowers",
        "rayDepth": 4,
        "camera": cam(2.0),
        "image": sky("sunflowers"),
        "dome": {"intensity": 1.5, "lightClamp": 6.0},
        "cave": cave(96, "186 170 148", 1.7),
    },
    {
        "name": "res160_fairway",
        "rayDepth": 9,
        "camera": cam(2.4, 0.04, 5.0),
        "image": sky("fairway"),
        "dome": {"intensity": 1.6, "lightClamp": 6.0},
        "cave": cave(160, "176 140 112", 1.6, (0.9, 0.30, 0.80)),
    },
    {
        "name": "res256_qwantani",
        "rayDepth": 14,
        "camera": cam(2.9),
        "image": sky("qwantani"),
        "dome": {"intensity": 1.5, "lightClamp": 7.0},
        "cave": cave(256, "168 120 96", 1.55, (0.7, 0.34, 0.78)),
    },
    {
        "name": "res384_kloofendal",
        "rayDepth": 9,
        "camera": cam(2.2, 0.05, 5.2),
        "image": sky("kloofendal"),
        "dome": {"intensity": 1.8, "lightClamp": 6.0},
        "cave": cave(384, "170 164 150", 1.65),
    },
    {
        "name": "res96_citrus",
        "rayDepth": 9,
        "camera": cam(1.95),
        "image": sky("citrus"),
        "dome": {"intensity": 1.4, "lightClamp": 5.0},
        "shader_voxel": gloss(),
        "cave": cave(96, "188 176 120", 1.8, (1.2, 0.28, 0.76)),
    },
    {
        "name": "res160_overcast",
        "rayDepth": 4,
        "camera": cam(3.1, 0.03, 5.0),
        "image": sky("overcast"),
        "dome": {"intensity": 1.7, "lightClamp": 4.0},
        "cave": cave(160, "150 148 144", 1.5),
    },
    {
        "name": "res256_lakeside",
        "rayDepth": 14,
        "camera": cam(2.05),
        "image": sky("lakeside"),
        "dome": {"intensity": 1.6, "lightClamp": 8.0},
        "cave": cave(256, "160 168 176", 1.6, (0.85, 0.32, 0.80)),
    },
    {
        "name": "res384_pink",
        "rayDepth": 9,
        "camera": cam(2.7, 0.045, 4.8),
        "image": sky("pink"),
        "dome": {"intensity": 1.4, "lightClamp": 6.0},
        "cave": cave(384, "186 150 148", 1.55, (1.1, 0.26, 0.82)),
    },
    {
        "name": "res160_night",
        "rayDepth": 14,
        "camera": cam(2.15),
        "image": sky("night"),
        "dome": {"intensity": 1.9, "lightClamp": 5.0},
        "cave": cave(160, "110 118 132", 1.45, (0.6, 0.36, 0.84)),
    },
    {
        "name": "res256_tucker",
        "rayDepth": 4,
        "camera": cam(3.0, 0.06, 5.0),
        "image": sky("tucker"),
        "dome": {"intensity": 1.5, "lightClamp": 9.0},
        "shader_voxel": {"diffuseCoeficent": 0.95, "giCoeficent": 0.5},
        "cave": cave(256, "164 154 140", 1.7, (1.4, 0.24, 0.74)),
    },
    {
        "name": "res384_umhlanga",
        "rayDepth": 9,
        "camera": cam(1.95),
        "image": sky("umhlanga"),
        "dome": {"intensity": 1.8, "lightClamp": 7.0},
        "cave": cave(384, "190 176 150", 1.6),
    },
    {
        "name": "res96_pretoria",
        "rayDepth": 14,
        "camera": cam(2.5, 0.035, 5.0),
        "image": sky("pretoria"),
        "dome": {"intensity": 1.3, "lightClamp": 5.0},
        "cave": cave(96, "154 160 130", 1.75, (1.0, 0.30, 0.78)),
    },
    {
        "name": "res256_suburban",
        "rayDepth": 9,
        "camera": cam(2.1),
        "image": sky("suburban"),
        "dome": {"intensity": 1.6, "lightClamp": 6.0},
        "cave": cave(256, "172 168 140", 1.6, (0.75, 0.33, 0.80)),
    },
    {
        "name": "res384_sunflowers_long",
        "rayDepth": 14,
        "camera": cam(3.2, 0.04, 5.0),
        "image": sky("sunflowers"),
        "dome": {"intensity": 2.0, "lightClamp": 8.0},
        "cave": cave(384, "186 170 148", 1.5),
    },
    {
        "name": "res160_fairway_wide",
        "rayDepth": 4,
        "camera": cam(1.9),
        "image": sky("fairway"),
        "dome": {"intensity": 1.5, "lightClamp": 6.0},
        "cave": cave(160, "180 150 120", 1.9, (1.3, 0.22, 0.70)),
    },
    {
        "name": "res256_qwantani_iris",
        "rayDepth": 9,
        "camera": cam(2.8, 0.055, 5.1),
        "image": sky("qwantani"),
        "dome": {"intensity": 1.7, "lightClamp": 7.0},
        "shader_voxel": gloss(),
        "cave": cave(256, "170 128 100", 1.55, (0.55, 0.38, 0.82)),
    },
]


def usable(path):
    try:
        if not path.is_file() or path.stat().st_size < 1024:
            return False
        with path.open("rb") as handle:
            return handle.read(4) == b"\x76\x2f\x31\x01"
    except OSError:
        return False


def busy_renders():
    out = subprocess.check_output(["ps", "-ax", "-o", "pid=,stat=,command="], text=True)
    found = []
    for line in out.splitlines():
        parts = line.split(None, 2)
        if len(parts) < 3:
            continue
        pid, stat, cmd = parts
        if stat[:1] in ("T", "Z"):
            continue
        exe = cmd.split()[0]
        if exe == "vxR" or exe.endswith("/vxR"):
            found.append((pid, stat, cmd))
    return found


def wait_for_renderer():
    while True:
        busy = busy_renders()
        if not busy:
            return
        print("waiting for vxR " + busy[0][0], flush=True)
        time.sleep(15)


def render_one(scene_path, image_path, res, samples, threads):
    wait_for_renderer()
    command = [
        str(VXR),
        "-r",
        "-scene",
        str(scene_path),
        "--res",
        res,
        "--samples",
        str(samples),
        "--seed",
        "11",
        "--threads",
        str(threads),
        "--quiet",
        "--out",
        str(image_path),
    ]
    print(" ".join(command), flush=True)
    completed = subprocess.run(command)
    return completed.returncode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="variation names, default all")
    parser.add_argument("--res", default="1600x900")
    parser.add_argument("--samples", type=int, default=32)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--scenes-only", action="store_true")
    parser.add_argument(
        "--preview",
        action="store_true",
        help="render the chosen variations to preview_*.png and stop",
    )
    args = parser.parse_args()

    if not BASE.is_file():
        raise SystemExit(f"missing base scene {BASE}")
    if not args.scenes_only and not VXR.is_file():
        raise SystemExit(f"missing renderer {VXR}")

    missing = [name for name, path in SKIES.items() if not usable(path)]
    if missing:
        print("skipping unreadable skies: " + ", ".join(missing), flush=True)

    wanted = set(args.names)
    chosen = []
    for item in VARIATIONS:
        if wanted and item["name"] not in wanted:
            continue
        sky_name = None
        for name, path in SKIES.items():
            if str(path) in item["image"]["imagePath"]:
                sky_name = name
                break
        if sky_name in missing:
            print(f"skip {item['name']}: sky {sky_name}", flush=True)
            continue
        chosen.append(item)
    unknown = wanted - {item["name"] for item in VARIATIONS}
    if unknown:
        raise SystemExit("unknown variation: " + ", ".join(sorted(unknown)))

    OUT.mkdir(parents=True, exist_ok=True)
    log_path = OUT / "render.log"
    log_file = log_path.open("a")

    class Tee:
        def write(self, data):
            sys.__stdout__.write(data)
            log_file.write(data)
            log_file.flush()

        def flush(self):
            sys.__stdout__.flush()
            log_file.flush()

    sys.stdout = Tee()
    sys.stderr = Tee()

    scene_dir = OUT / "scenes"
    scene_dir.mkdir(parents=True, exist_ok=True)
    base_text = BASE.read_text()
    failures = []
    print(f"study2 {len(chosen)} variations -> {OUT}", flush=True)

    for spec in chosen:
        scene_path = scene_dir / f"{spec['name']}.vx"
        scene_path.write_text(build_scene(base_text, spec))
        print(f"scene {scene_path}", flush=True)
        if args.scenes_only:
            continue
        image_name = f"preview_{spec['name']}.png" if args.preview else f"{spec['name']}.png"
        image_path = OUT / image_name
        code = render_one(
            scene_path, image_path, args.res, args.samples, args.threads
        )
        if code != 0:
            failures.append(spec["name"])
            print(f"FAILED {spec['name']} exit {code}", flush=True)
        else:
            print(f"done {spec['name']}", flush=True)

    if failures:
        print("failed: " + ", ".join(failures), flush=True)
        return 1
    print(f"all {len(chosen)} variations finished", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
