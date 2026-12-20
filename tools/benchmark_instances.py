"""Reproduce the standalone pebble studies in ROADMAP.md. Requires NumPy."""
import argparse
import json
from pathlib import Path
import shutil
from statistics import median
import subprocess
from tempfile import TemporaryDirectory

import numpy as np

import instance_garden as garden


def measure(binary, root, count, shared, stress=False):
    scene = root / "stones.vx"
    materials = garden.prototypes("") if shared else garden.finishes()
    scene.write_text(garden.fixture() + materials + "".join(garden.instances(count, shared, stress=stress)))
    stats = scene.with_suffix(".json")
    command = [binary, "-r", "-scene", scene, "--accel", "bvh", "--threads", "4",
               "--seed", "271828", "--res", "384x216", "--samples", "4", "--no-denoise",
               "--quiet", "--out", scene.with_suffix(".png"), "--stats-out", stats]
    rows = []
    for _ in range(3):
        log = subprocess.check_output(command, text=True)
        loads = log.count("PLY: Num vertex:")
        assert loads == (4 if shared else count), loads
        report = json.loads(stats.read_text())
        assert report["checks"]["all_ok"] and not report["build"]["fast_math"]
        times = report["timings_sec"]
        rows.append(dict(peak_mib=report["process"]["peak_rss_bytes"] / 2**20,
                         parse_ms=1000*times["scene_parse"], build_ms=1000*times["scene_build"],
                         render_ms=1000*times["render_wall"]))
    print(count, "shared" if shared else "baked", loads, "mesh loads",
          {key: round(median(r[key] for r in rows), 2) for key in rows[0]}, flush=True)
    pixels = np.load(scene.with_suffix(".npy"))
    assert pixels.dtype == np.float64 and np.isfinite(pixels).all()
    return pixels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", nargs="?", default="./build/vxR")
    parser.add_argument("--stress", action="store_true", help="Compare 6,000 and 30,000 shared stones")
    args = parser.parse_args()
    binary = args.binary
    garden.OUT.mkdir(parents=True, exist_ok=True)
    vertices, faces = garden.sphere()
    with TemporaryDirectory(prefix="vxR pebbles ") as tmp:
        root = Path(tmp)
        for i in range(4):
            garden.pebble(i, vertices, faces)
            shutil.copy(garden.OUT / f"pebble{i}.ply", root)
        if args.stress:
            for count in (6000, 30000):
                measure(binary, root, count, True, stress=True)
            return
        measure(binary, root, 1, True)
        shared = measure(binary, root, 1000, True)
        measure(binary, root, 10000, True)
        baked = measure(binary, root, 1000, False)
        print("1,000 placements, mean absolute RGB difference", np.abs(shared - baked).mean())


if __name__ == "__main__":
    main()
