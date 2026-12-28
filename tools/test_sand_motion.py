"""Score a quarter-pixel camera walk over quartz sand against five independent 4K views."""
import argparse
import json
import math
from pathlib import Path
import subprocess

import numpy as np

from check_mesh_emission import node

W, H, SCALE = 320, 180, 12
FOCAL = 2.58
GATE = 1.2332671535, 1.8
PITCH_X = 12*math.tan(GATE[1]/2)/FOCAL/W
PITCH_Y = 12*math.tan(GATE[0]/2)/FOCAL/H
Y = np.array([.2126, .7152, .0722])


def shot(frame, mode):
    # Straight down. Film columns run towards -X and rows towards -Z.
    # Only the pinhole translates. Keep the lamp and material coordinates fixed.
    x, z = .25*frame*PITCH_X, .25*frame*PITCH_Y
    scene = "#vxR scene\n#format ascii 1.0\n"
    scene += node("settings", "RenderSettings", resolution="320 180", pixelSamples=128,
                  rayDepth=0, giMultiplier=1, numThreads=1)
    scene += node("camera", "Camera", focusDistance=6, thinLens=1, lensSize=0,
                  horizontalAperture=GATE[0], verticalAperture=GATE[1], focalLength=FOCAL,
                  pixelRadius=1, pixelFilter=f'"{mode}"',
                  transform="[.7071067811865476 -.7071067811865476 0 0 "
                            f"0 0 1 0 -.7071067811865476 -.7071067811865476 0 0 {x} 6 {z} 1]")
    scene += node("quartz", "Shader", brdf='"ggx"', ior=1.54, roughness=.41,
                  diffuseSigma=.38, multipleScattering=1, sandSeed=319, sandRelief=.43,
                  sandQuartzFraction=.42, sandGrainSize=.00041*12.4729806082)
    scene += node("surface", "Plane", planeType='"Y"', x=0, y=0, z=0,
                  pointA="0 0 0", pointB="1 0 0", pointC="0 0 1",
                  color="213 153 89", shader='"quartz"')
    return scene + node("sun", "DirectLight", intensity=2.8, color="255 255 255",
                        orientation="-.25 -1 .30", samples=1, castShadows='"true"')


def render(args, name, frame):
    fine = name == "reference"
    scale, samples, seed = (SCALE, 4, 314159+frame) if fine else (1, 128, 271828)
    stem = args.out.resolve() / f"{name}-{frame}"
    source, data = stem.with_suffix(".vx"), stem.with_suffix(".json")
    scene = shot(frame, "box" if fine else name)
    if not args.measure_only:
        source.write_text(scene)
        subprocess.run([args.exe, "-r", "-scene", source, "--threads", "1", "--accel", "bvh",
                        "--res", f"{W*scale}x{H*scale}", "--samples", str(samples), "--seed", str(seed),
                        "--quiet", "--no-denoise", "--out", stem.with_suffix(".png"),
                        "--stats-out", data], check=True, stdout=subprocess.DEVNULL)
    stats = json.loads(data.read_text())
    assert source.read_text() == scene and stats["checks"]["all_ok"] and not stats["build"]["fast_math"]
    assert stats["config"]["seed"] == seed and stats["config"]["pixel_samples"] == samples
    pixels = np.load(stem.with_suffix(".npy"), mmap_mode="r")
    assert pixels.shape == (H*scale, W*scale, 3) and pixels.dtype == np.float64
    luminance = pixels @ Y
    assert np.isfinite(luminance).all() and luminance.max() > luminance.mean() > 0
    return luminance.reshape(H, scale, W, scale).mean(axis=(1, 3))


def errors(test, reference):
    # Include true camera motion and changing specular response on both
    # sides. Only score the residual after subtracting the reference change.
    delta = test-reference
    return dict(mae=float(np.abs(delta).mean()), rmse=float(np.sqrt((delta**2).mean())),
                change_mae=float(np.abs(np.diff(delta, axis=0)).mean()),
                mean_y=float(test.mean()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=Path("build/vxR"))
    parser.add_argument("--out", type=Path, default=Path("images/sand-motion"))
    parser.add_argument("--measure-only", action="store_true")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    frames = {}
    for mode in ("legacy", "box", "reference"):
        frames[mode] = np.stack([render(args, mode, i) for i in range(5)])
        print(f"{mode} mean Y {frames[mode].mean():.6g}", flush=True)
    report = {k: errors(frames[k], frames["reference"]) for k in ("legacy", "box")}
    text = json.dumps(report, indent=2, allow_nan=False)
    (args.out / "metrics.json").write_text(text+"\n")
    print(text)
    assert report["box"]["mae"] < report["legacy"]["mae"]
    assert report["box"]["change_mae"] < report["legacy"]["change_mae"]


if __name__ == "__main__":
    main()
