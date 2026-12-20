"""Measure visible grid self-shadowing with one pupil-centre ray per pixel.

Use a current vxR build made with CMake's Unix Makefiles generator. Example:
python3 tools/measure_grid_shadows.py --build build scenes/garden/instances/garden_pebbles_stress.vx

The percentage counts visible, sun-facing pixels whose first opaque blocker
toward the HDR sun is a different voxel of the same grid. 'near' is a subset
closer than 1e-6 scene units. 'grounded' counts voxels connected by faces to
the grid's bottom layer, independent of the grid's world-space placement.
"""
import argparse
import json
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory


def build_probe(build, work):
    """Replace only main in a temporary link using the renderer's own flags."""
    target = build / "CMakeFiles/vxR.dir"
    if not all((target / name).is_file() for name in ("link.txt", "flags.make", "source/main.cpp.o")):
        raise ValueError(f"expected a built vxR Unix Makefiles target in {build}")
    flags = []
    for line in (target / "flags.make").read_text().splitlines():
        if line.startswith("CXX_"):
            flags.extend(shlex.split(line.partition("=")[2]))
    link = shlex.split((target / "link.txt").read_text())
    source = Path(__file__).resolve().with_suffix(".cpp")
    obj = work / "probe.o"
    exe = work / "probe"
    link[link.index("CMakeFiles/vxR.dir/source/main.cpp.o")] = str(obj)
    link[link.index("-o") + 1] = str(exe)
    subprocess.run([link[0], *flags, "-c", source, "-o", obj], cwd=build, check=True)
    subprocess.run(link, cwd=build, check=True)
    return exe


def measure(probe, scene, grid, width, height):
    output = subprocess.check_output([probe, scene.resolve(), grid, str(width), str(height)], text=True)
    prefix = "GRID_SHADOWS "
    for line in output.splitlines():
        if line.startswith(prefix):
            stats = json.loads(line[len(prefix):])
            facing = stats["sun_facing"]
            stats["self_shadow_pct"] = 100 * stats["self_shadowed"] / facing if facing else None
            stats["unsupported"] = stats["active"] - stats["grounded"]
            return dict(scene=str(scene), grid=grid, width=width, height=height, **stats)
    raise ValueError(f"no measurement for {scene}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("scenes", nargs="+", type=Path)
    parser.add_argument("--build", type=Path, default=Path("build"))
    parser.add_argument("--grid", default="tiger_blocks")
    parser.add_argument("--res", default="3840x2160", metavar="WIDTHxHEIGHT")
    args = parser.parse_args()
    try:
        width, height = map(int, args.res.lower().split("x"))
        if not (0 < width <= 65535 and 0 < height <= 65535):
            raise ValueError("invalid resolution")
        for scene in args.scenes:
            if not scene.is_file():
                raise ValueError(f"missing scene {scene}")
        with TemporaryDirectory() as work:
            probe = build_probe(args.build, Path(work).resolve())
            results = [measure(probe, scene, args.grid, width, height) for scene in args.scenes]
        print(json.dumps(results, indent=2))
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"{parser.prog} failed for {error}\n")


if __name__ == "__main__":
    main()
