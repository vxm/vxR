"""Render five identical lights at 4K and measure defocus with straight and curved blades."""
import argparse
import json
import math
from pathlib import Path
import subprocess

import numpy as np

from check_mesh_emission import node


def lights(distance=20, spacing=3.2, radius=.036):
    # Five 64-sided disks face +Y. Camera Y is 6 in both lens tests.
    vertices, faces = [], []
    count = 64
    y = 6-distance
    for x in (-2*spacing, -spacing, 0, spacing, 2*spacing):
        first = len(vertices)
        vertices.append(f"{x} {y} 0")
        for i in range(count):
            a = math.tau*i/count
            vertices.append(f"{x+radius*math.cos(a)} {y} {radius*math.sin(a)}")
            faces.append(f"3 {first} {first+1+(i+1)%count} {first+1+i}")
    return "\n".join(["ply", "format ascii 1.0", f"element vertex {len(vertices)}",
                      "property double x", "property double y", "property double z",
                      f"element face {len(faces)}", "property list uchar int vertex_indices",
                      "end_header", *vertices, *faces, ""])


def scene(curvature):
    camera = "#vxR scene\n#format ascii 1.0\n"
    camera += node("settings", "RenderSettings", resolution="3840 2160", pixelSamples=4,
                   rayDepth=0, giMultiplier=1, numThreads=2)
    camera += node("camera", "Camera", lensModel='"triplet"', focusDistance=2.6,
                   lensMmPerUnit=85, sensorWidthMM=46.22, stopDiameterMM=5.6,
                   apertureBlades=5, bladeRotation=18, bladeCurvature=curvature, sensorGain=210,
                   horizontalAperture=1.2332671535, verticalAperture=1.8,
                   focalLength=1, lensSize=0, pixelRadius=0,
                   transform="[.7071067811865476 -.7071067811865476 0 0 "
                             "0 0 1 0 -.7071067811865476 -.7071067811865476 0 0 0 6 0 1]")
    camera += node("matte", "Shader", brdf='"ggx"', roughness=.7)
    return camera + node("disks", "Geometry", filePath='"disks.ply"', shader='"matte"',
                         color="0 0 0", emission="16 11 5",
                         transform="[1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1]")


def measure(stem, samples, half_height=128):
    stats = json.loads(stem.with_suffix(".json").read_text())
    assert stats["checks"]["all_ok"] and not stats["build"]["fast_math"]
    lo, hi = 1080-half_height, 1080+half_height
    assert stats["config"]["detail"] == dict(x=0, y=lo, width=3840, height=hi-lo, samples=samples)
    image = np.load(stem.with_suffix(".npy"), mmap_mode="r")
    assert image.dtype == np.float64 and image.shape == (2160, 3840, 3)
    # Check that the higher-sample strip covers every light.
    assert not image[:lo].any() and not image[hi:].any()
    strip = image[lo:hi] @ [.2126, .7152, .0722]
    assert np.isfinite(strip).all() and strip.min() == 0
    values = []
    for start in range(0, 3840, 768):
        light = strip[:, start:start+768]
        assert not light[:, :2].any() and not light[:, -2:].any()
        energy = light.sum()
        assert energy > 0
        y, x = np.nonzero(light)
        weight = light[y, x]
        cx, cy = x@weight/energy, y@weight/energy
        radius = np.hypot(x-cx, y-cy)
        order = radius.argsort()
        r80 = radius[order[np.searchsorted(np.cumsum(weight[order]), .8*energy)]]
        rms = math.sqrt((radius**2)@weight/energy)
        values.append(dict(x=start+cx, y=lo+cy, sum_y=energy, diameter80_px=2*r80, rms_radius_px=rms))
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=Path("build/vxR"))
    parser.add_argument("--out", type=Path, default=Path("images/optics"))
    parser.add_argument("--samples", type=int, default=2048, help="Samples per pixel in the light strip")
    parser.add_argument("--measure-only", action="store_true")
    args = parser.parse_args()
    if args.samples <= 4:
        parser.error("Use at least five samples")
    root = args.out.resolve()
    root.mkdir(parents=True, exist_ok=True)
    results = {}
    if not args.measure_only:
        (root/"disks.ply").write_text(lights())
    for shape, curvature in (("straight", 0), ("curved", .8)):
        stem = root / (shape+"-4k")
        if not args.measure_only:
            stem.with_suffix(".vx").write_text(scene(curvature))
            subprocess.run([args.exe, "-r", "-scene", stem.with_suffix(".vx"), "--threads", "2",
                            "--res", "3840x2160", "--samples", "4", "--seed", "271828",
                            "--detail", f"0,952,3840,256,{args.samples}", "--no-denoise",
                            "--accel", "bvh", "--out", stem.with_suffix(".png"),
                            "--stats-out", stem.with_suffix(".json")], check=True)
        results[shape] = measure(stem, args.samples)
    # Compare the central light with the geometric area ratio. Radiometry
    # through the lens also includes angle, aberrations and Fresnel losses.
    h = math.pi/5
    angle = math.asin(.8*math.sin(h))
    area_ratio = 1 + (2*angle-math.sin(2*angle))/(.8**2*math.sin(2*h))
    ratio = results["curved"][2]["sum_y"]/results["straight"][2]["sum_y"]
    results.update(pupil_area_ratio=area_ratio, centre_energy_ratio=ratio)
    (root/"bokeh.json").write_text(json.dumps(results, indent=2, allow_nan=False)+"\n")
    print(f"Centre energy ratio {ratio:.6f}, area ratio {area_ratio:.6f}")
    if args.samples >= 1024:
        assert abs(ratio/area_ratio-1) < .02


if __name__ == "__main__":
    main()
