#!/usr/bin/env python3
"""Write a tree of sunflowers variations and render each leaf in order.

The tree has four branches. Camera tightens the open sunflower frame
(field of view, a mild iris, a mild glow, focus). The other branches put
the same statues in one cave chamber and change a single axis: grid size
or resolution, noise carve/add, or the voxel shader coefficients.

Each leaf is written to a .vx file and rendered before the next leaf.
Frames that already have a png and an exr are left on disk. The denoiser
stays on.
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

# Shared cave look. Size is the full width of the cube. Resolution is the
# voxel count along each edge. Branches below override one field at a time.
LOOK = {"focalLength": 2.35, "lensSize": 0.0, "pixelRadius": 0.0}
CHAMBER = {
    "resolution": 320,
    "size": 13,
    "origin": "0 0.25 0",
    "color": "186 170 148",
    "mouthRadius": 1.65,
    "skylight": 12,
}
NOISE = {
    **CHAMBER,
    "noiseScale": 0.9,
    "noiseCarve": 0.32,
    "noiseAdd": 0.78,
}
FIELDS = ("camera", "dome", "shader1", "shader_voxel", "cave")


def limb(name, children, **deltas):
    node = {"name": name, "children": children}
    node.update(deltas)
    return node


def shot(name, **deltas):
    deltas["name"] = name
    return deltas


# Leaves are the renders. A branch passes its deltas down, and each shot
# changes one thing.
TREE = [
    limb(
        "camera",
        [
            shot(
                "open_zoom",
                camera={"focalLength": 2.4, "lensSize": 0.0, "pixelRadius": 0.0},
            ),
            shot(
                "open_closer",
                camera={"focalLength": 2.75, "lensSize": 0.0, "pixelRadius": 0.0},
            ),
            shot(
                "open_iris",
                camera={
                    "focalLength": 2.4,
                    "lensSize": 0.035,
                    "focusDistance": 5.0,
                    "pixelRadius": 0.0,
                },
            ),
            shot(
                "open_glow",
                camera={
                    "focalLength": 2.4,
                    "lensSize": 0.0,
                    "pixelRadius": 0.0,
                    "glow": 0.05,
                    "glowSpread": 0.016,
                },
            ),
            shot(
                "open_near_focus",
                camera={
                    "focalLength": 2.45,
                    "lensSize": 0.05,
                    "focusDistance": 3.5,
                    "pixelRadius": 0.0,
                },
            ),
        ],
    ),
    limb(
        "grid",
        [
            shot("grid_size_12", cave={"size": 12}),
            shot("grid_size_13", cave={"size": 13}),
            shot("grid_size_16", cave={"size": 16}),
            shot("grid_res_256", cave={"resolution": 256}),
            shot("grid_res_384", cave={"resolution": 384}),
        ],
        camera=LOOK,
        cave=CHAMBER,
    ),
    limb(
        "noise",
        [
            shot("noise_carve_mild", cave={"noiseCarve": 0.18}),
            shot("noise_carve_deep", cave={"noiseCarve": 0.46}),
            shot("noise_add_sparse", cave={"noiseAdd": 0.88}),
            shot("noise_add_lumpy", cave={"noiseAdd": 0.64}),
            shot("noise_fine", cave={"noiseScale": 0.45}),
            shot("noise_broad", cave={"noiseScale": 1.7}),
        ],
        camera=LOOK,
        cave=NOISE,
    ),
    limb(
        "shader",
        [
            shot(
                "shader_matte",
                shader_voxel={
                    "diffuseCoeficent": 0.98,
                    "giCoeficent": 0.10,
                    "reflectionCoefficent": 0.0,
                },
            ),
            shot(
                "shader_gi",
                shader_voxel={
                    "diffuseCoeficent": 0.62,
                    "giCoeficent": 0.85,
                    "reflectionCoefficent": 0.0,
                },
            ),
            shot(
                "shader_sheen",
                shader_voxel={
                    "diffuseCoeficent": 0.68,
                    "giCoeficent": 0.30,
                    "reflectionCoefficent": 0.28,
                },
            ),
            shot(
                "shader_soft",
                shader_voxel={
                    "diffuseCoeficent": 0.80,
                    "giCoeficent": 0.40,
                    "reflectionCoefficent": 0.14,
                    "reflectionRadius": 0.06,
                },
            ),
        ],
        camera=LOOK,
        cave=CHAMBER,
    ),
]


def merged(parent, node):
    spec = {}
    for key in FIELDS:
        base = dict(parent.get(key, {}))
        if key in node:
            base.update(node[key])
        if base:
            spec[key] = base
    if "point" in node:
        spec["point"] = dict(node["point"])
    elif "point" in parent:
        spec["point"] = dict(parent["point"])
    return spec


def leaves(node, parent=None, prefix=""):
    if isinstance(node, list):
        found = []
        for item in node:
            found.extend(leaves(item, parent, prefix))
        return found
    parent = parent or {}
    spec = merged(parent, node)
    path = f"{prefix}/{node['name']}" if prefix else node["name"]
    children = node.get("children")
    if children:
        found = []
        for child in children:
            found.extend(leaves(child, spec, path))
        return found
    spec = dict(spec)
    spec["name"] = node["name"]
    spec["path"] = path
    return [spec]


VARIATIONS = leaves(TREE)
_names = [item["name"] for item in VARIATIONS]
if len(_names) != len(set(_names)):
    raise SystemExit("duplicate variation names")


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


def frame_done(name):
    png = OUT / f"{name}.png"
    exr = OUT / f"{name}.exr"
    return (
        png.is_file()
        and exr.is_file()
        and png.stat().st_size > 100_000
        and exr.stat().st_size > 1_000_000
    )


def render_in_progress():
    result = subprocess.run(
        ["ps", "-ax", "-o", "pid=,command="],
        check=False,
        capture_output=True,
        text=True,
    )
    hits = []
    for line in result.stdout.splitlines():
        if "vxR" in line and " -r " in line and "-scene" in line:
            hits.append(line.strip())
    return hits


def render_one(scene_path, image_path, res, samples, threads):
    # Denoiser stays on. Do not pass --no-denoise.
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
    global OUT
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("names", nargs="*", help="variation names, default all")
    parser.add_argument("--res", default="1920x1080")
    parser.add_argument("--samples", type=int, default=32)
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=None,
        help="png, exr, and scenes directory (default: sunflower_study)",
    )
    parser.add_argument("--scenes-only", action="store_true")
    parser.add_argument(
        "--rerender",
        action="store_true",
        help="render again even when png and exr are already on disk",
    )
    args = parser.parse_args()
    if args.out_dir is not None:
        OUT = args.out_dir

    if not BASE.is_file():
        raise SystemExit(f"missing base scene {BASE}")
    if not args.scenes_only and not VXR.is_file():
        raise SystemExit(f"missing renderer {VXR}")
    if not args.scenes_only:
        busy = render_in_progress()
        if busy:
            print("renderer already running:", flush=True)
            for line in busy:
                print(line, flush=True)
            return 1

    wanted = set(args.names)
    chosen = [item for item in VARIATIONS if not wanted or item["name"] in wanted]
    unknown = wanted - {item["name"] for item in VARIATIONS}
    if unknown:
        raise SystemExit("unknown variation: " + ", ".join(sorted(unknown)))

    print(f"{len(chosen)} variations", flush=True)
    for spec in chosen:
        print(f"  {spec['path']}", flush=True)

    scene_dir = OUT / "scenes"
    scene_dir.mkdir(parents=True, exist_ok=True)
    base_text = BASE.read_text()
    failures = []
    skipped = []

    for spec in chosen:
        scene_path = scene_dir / f"{spec['name']}.vx"
        scene_path.write_text(build_scene(base_text, spec))
        print(f"scene {scene_path}", flush=True)
        if args.scenes_only:
            continue
        if not args.rerender and frame_done(spec["name"]):
            skipped.append(spec["name"])
            print(f"skip {spec['name']}", flush=True)
            continue
        image_path = OUT / f"{spec['name']}.png"
        code = render_one(
            image_path=image_path,
            scene_path=scene_path,
            res=args.res,
            samples=args.samples,
            threads=args.threads,
        )
        if code != 0:
            failures.append(spec["name"])
            print(f"FAILED {spec['name']} exit {code}", flush=True)
        else:
            print(f"done {spec['name']}", flush=True)

    if failures:
        print("failed: " + ", ".join(failures), flush=True)
        return 1
    note = f" ({len(skipped)} already on disk)" if skipped else ""
    print(f"all {len(chosen)} variations finished{note}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
