#!/usr/bin/env python3
"""Write variations of the sunflowers study and render them one at a time.

Each scene is the sunflowers sky and the same statues. Cameras stay close to
that frame, with a slightly tighter field of view. Cave scenes fill a dense
voxel grid and leave a room, plus a mouth toward the camera, so the statues
sit inside the voxels.
"""

import argparse
import re
import subprocess
import sys
from pathlib import Path

BASE = Path(
    "/private/var/folders/mv/4v3pzq4s6v556l2y6dxt9l7h0000gn/T/opencode/vxdemo/hdri_sunflowers.vx"
)
OUT = Path(
    "/private/var/folders/mv/4v3pzq4s6v556l2y6dxt9l7h0000gn/T/opencode/vxdemo/sunflower_study"
)
VXR = Path("/Users/mblanc/Documents/GitHub/vxR/build/release/vxR")

ROOM_MIN = "-2.4 -0.62 -2.9"
ROOM_MAX = "3.3 1.55 2.6"
MOUTH = "-4.6 0.15 -4.6"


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
        + (
            f"    noiseScale = {spec['noiseScale']}\n"
            f"    noiseCarve = {spec.get('noiseCarve', 0.32)}\n"
            f"    noiseAdd = {spec.get('noiseAdd', 0.78)}\n"
            if "noiseScale" in spec
            else ""
        )
        + "}\n\n"
    )


def build_scene(base_text, spec):
    header, nodes = split_scene(base_text)
    written = [header]
    for chunk in nodes:
        name = node_name(chunk)
        if name == "persp":
            for key, value in spec.get("camera", {}).items():
                chunk = set_attr(chunk, key, value)
        elif name == "dome":
            for key, value in spec.get("dome", {}).items():
                chunk = set_attr(chunk, key, value)
        elif name == "shader_1":
            for key, value in spec.get("shader1", {}).items():
                chunk = set_attr(chunk, key, value)
        elif name == "shader_voxel":
            for key, value in spec.get("shader_voxel", {}).items():
                chunk = set_attr(chunk, key, value)
        elif name == "floor":
            if spec.get("cave"):
                chunk = set_attr(chunk, "active", '"false"')
        elif name == "grid":
            if spec.get("cave"):
                chunk = cave_node(spec["cave"])
        elif name == "point_light" and spec.get("point"):
            point = spec["point"]
            chunk = set_attr(chunk, "active", '"true"')
            chunk = set_attr(
                chunk,
                "transform",
                f"[1 0 0 0 0 1 0 0 0 0 1 0 {point['origin']} 1]",
            )
            chunk = set_attr(chunk, "intensity", point["intensity"])
            chunk = set_attr(chunk, "color", point["color"])
        written.append(chunk)
    return "".join(written)


# The open frames keep the sunflower sky. The cave frames put the same
# statues in a voxel chamber. Camera changes stay small.
VARIATIONS = [
    {
        "name": "open_zoom",
        "camera": {"focalLength": 2.4, "lensSize": 0.0, "pixelRadius": 0.0},
    },
    {
        "name": "open_closer",
        "camera": {"focalLength": 2.75, "lensSize": 0.0, "pixelRadius": 0.0},
    },
    {
        "name": "open_iris",
        "camera": {
            "focalLength": 2.4,
            "lensSize": 0.035,
            "focusDistance": 5.0,
            "pixelRadius": 0.0,
        },
    },
    {
        "name": "open_glow",
        "camera": {
            "focalLength": 2.4,
            "lensSize": 0.0,
            "pixelRadius": 0.0,
            "glow": 0.05,
            "glowSpread": 0.016,
        },
    },
    {
        "name": "open_near_focus",
        "camera": {
            "focalLength": 2.45,
            "lensSize": 0.05,
            "focusDistance": 3.5,
            "pixelRadius": 0.0,
        },
    },
    {
        "name": "cave_hall",
        "camera": {"focalLength": 2.25, "lensSize": 0.0, "pixelRadius": 0.0},
        "cave": {
            "resolution": 384,
            "size": 13,
            "origin": "0 0.25 0",
            "color": "186 170 148",
            "mouthRadius": 1.7,
            "noiseScale": 0.85,
            "noiseCarve": 0.30,
            "noiseAdd": 0.80,
        },
    },
    {
        "name": "cave_dense",
        "camera": {"focalLength": 2.4, "lensSize": 0.0, "pixelRadius": 0.0},
        "cave": {
            "resolution": 384,
            "size": 12,
            "origin": "0 0.2 0",
            "color": "176 164 146",
            "mouthRadius": 1.45,
            "noiseScale": 0.45,
            "noiseCarve": 0.38,
            "noiseAdd": 0.84,
        },
    },
    {
        "name": "cave_tight_mouth",
        "camera": {"focalLength": 2.55, "lensSize": 0.0, "pixelRadius": 0.0},
        "cave": {
            "resolution": 352,
            "size": 14,
            "origin": "0 0.3 0",
            "color": "168 158 142",
            "mouthRadius": 1.15,
        },
    },
    {
        "name": "cave_wide",
        "camera": {"focalLength": 2.15, "lensSize": 0.0, "pixelRadius": 0.0},
        "cave": {
            "resolution": 320,
            "size": 16,
            "origin": "0 0.4 0",
            "color": "190 176 154",
            "mouthRadius": 2.15,
            "noiseScale": 1.4,
            "noiseCarve": 0.42,
            "noiseAdd": 0.70,
        },
    },
    {
        "name": "cave_big",
        "camera": {"focalLength": 2.35, "lensSize": 0.0, "pixelRadius": 0.0},
        "cave": {
            "resolution": 352,
            "size": 18,
            "origin": "0 0.5 0",
            "color": "180 168 150",
            "mouthRadius": 1.85,
        },
    },
    {
        "name": "cave_moody",
        "camera": {"focalLength": 2.4, "lensSize": 0.0, "pixelRadius": 0.0},
        "dome": {"intensity": 0.85, "lightClamp": 4.0},
        "cave": {
            "resolution": 352,
            "size": 13,
            "origin": "0 0.25 0",
            "color": "150 140 128",
            "mouthRadius": 1.5,
        },
    },
    {
        "name": "cave_bright",
        "camera": {"focalLength": 2.3, "lensSize": 0.0, "pixelRadius": 0.0},
        "dome": {"intensity": 2.4, "lightClamp": 9.0},
        "cave": {
            "resolution": 384,
            "size": 13,
            "origin": "0 0.25 0",
            "color": "198 184 162",
            "mouthRadius": 1.75,
        },
    },
    {
        "name": "cave_lantern",
        "camera": {"focalLength": 2.4, "lensSize": 0.0, "pixelRadius": 0.0},
        "dome": {"intensity": 1.05, "lightClamp": 5.0},
        "point": {"origin": "0.2 1.15 -0.4", "intensity": 4.5, "color": "255 214 170"},
        "cave": {
            "resolution": 384,
            "size": 13,
            "origin": "0 0.25 0",
            "color": "170 158 142",
            "mouthRadius": 1.55,
        },
    },
    {
        "name": "cave_sheen",
        "camera": {"focalLength": 2.45, "lensSize": 0.0, "pixelRadius": 0.0},
        "shader1": {"reflectionCoefficent": 0.12, "diffuseCoeficent": 0.85},
        "shader_voxel": {
            "reflectionCoefficent": 0.22,
            "diffuseCoeficent": 0.7,
            "giCoeficent": 0.35,
        },
        "cave": {
            "resolution": 384,
            "size": 13,
            "origin": "0 0.25 0",
            "color": "182 172 156",
            "mouthRadius": 1.6,
        },
    },
    {
        "name": "cave_warm",
        "camera": {"focalLength": 2.4, "lensSize": 0.0, "pixelRadius": 0.0},
        "cave": {
            "resolution": 352,
            "size": 13,
            "origin": "0 0.2 0",
            "color": "198 150 112",
            "mouthRadius": 1.55,
        },
    },
    {
        "name": "cave_cool",
        "camera": {"focalLength": 2.4, "lensSize": 0.0, "pixelRadius": 0.0},
        "dome": {"intensity": 1.4, "lightClamp": 5.5},
        "cave": {
            "resolution": 352,
            "size": 13,
            "origin": "0 0.2 0",
            "color": "148 158 168",
            "mouthRadius": 1.55,
        },
    },
    {
        "name": "cave_dof",
        "camera": {
            "focalLength": 2.4,
            "lensSize": 0.04,
            "focusDistance": 5.1,
            "pixelRadius": 0.0,
        },
        "cave": {
            "resolution": 384,
            "size": 13,
            "origin": "0 0.25 0",
            "color": "186 170 148",
            "mouthRadius": 1.65,
        },
    },
    {
        "name": "cave_low_room",
        "camera": {"focalLength": 2.5, "lensSize": 0.0, "pixelRadius": 0.0},
        "cave": {
            "resolution": 360,
            "size": 12,
            "origin": "0 0.05 0",
            "color": "174 162 146",
            "roomMax": "3.3 1.35 2.6",
            "mouthRadius": 1.35,
        },
    },
    {
        "name": "cave_glow",
        "camera": {
            "focalLength": 2.4,
            "lensSize": 0.0,
            "pixelRadius": 0.0,
            "glow": 0.06,
            "glowSpread": 0.02,
        },
        "cave": {
            "resolution": 384,
            "size": 13,
            "origin": "0 0.25 0",
            "color": "186 170 148",
            "mouthRadius": 1.6,
            "noiseScale": 1.1,
            "noiseCarve": 0.28,
            "noiseAdd": 0.82,
        },
    },
    {
        "name": "cave_eaten",
        "camera": {"focalLength": 2.35, "lensSize": 0.0, "pixelRadius": 0.0},
        "cave": {
            "resolution": 320,
            "size": 14,
            "origin": "0 0.3 0",
            "color": "168 154 138",
            "mouthRadius": 1.5,
            "noiseScale": 0.55,
            "noiseCarve": 0.46,
            "noiseAdd": 0.88,
        },
    },
    {
        "name": "cave_crust",
        "camera": {
            "focalLength": 2.6,
            "lensSize": 0.03,
            "focusDistance": 5.0,
            "pixelRadius": 0.0,
        },
        "shader_voxel": {"diffuseCoeficent": 0.8, "giCoeficent": 0.55},
        "cave": {
            "resolution": 288,
            "size": 15,
            "origin": "0 0.35 0",
            "color": "198 176 150",
            "mouthRadius": 1.8,
            "noiseScale": 1.6,
            "noiseCarve": 0.22,
            "noiseAdd": 0.66,
        },
    },
]


def render_one(scene_path, image_path, res, samples, threads):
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
    parser.add_argument("--res", default="1920x1080")
    parser.add_argument("--samples", type=int, default=48)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--scenes-only", action="store_true")
    args = parser.parse_args()

    if not BASE.is_file():
        raise SystemExit(f"missing base scene {BASE}")
    if not args.scenes_only and not VXR.is_file():
        raise SystemExit(f"missing renderer {VXR}")

    wanted = set(args.names)
    chosen = [item for item in VARIATIONS if not wanted or item["name"] in wanted]
    unknown = wanted - {item["name"] for item in VARIATIONS}
    if unknown:
        raise SystemExit("unknown variation: " + ", ".join(sorted(unknown)))

    scene_dir = OUT / "scenes"
    scene_dir.mkdir(parents=True, exist_ok=True)
    base_text = BASE.read_text()
    failures = []

    for spec in chosen:
        scene_path = scene_dir / f"{spec['name']}.vx"
        scene_path.write_text(build_scene(base_text, spec))
        print(f"scene {scene_path}", flush=True)
        if args.scenes_only:
            continue
        image_path = OUT / f"{spec['name']}.png"
        code = render_one(image_path=image_path, scene_path=scene_path, res=args.res,
                          samples=args.samples, threads=args.threads)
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
