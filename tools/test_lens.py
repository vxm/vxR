"""Compare the original triplet and four-element Garden prescription at the same 4K focus."""
import argparse
import json
from pathlib import Path
import subprocess

from check_mesh_emission import node
from test_bokeh import lights, measure


FOCUS = 10.1883757292


def scene(lens, width, gain):
    # Gate and gain are matched to the original triplet paraxially and on axis.
    result = "#vxR scene\n#format ascii 1.0\n"
    result += node("settings", "RenderSettings", resolution="3840 2160", pixelSamples=4,
                   rayDepth=0, giMultiplier=1, numThreads=1)
    result += node("camera", "Camera", lensModel='"spherical"', lensFile=f'"{lens}"',
                   focusDistance=FOCUS, lensMmPerUnit=85, sensorWidthMM=width, stopDiameterMM=3,
                   apertureBlades=7, bladeRotation=12, sensorGain=gain, pixelFilter='"box"',
                   horizontalAperture=1.2332671535, verticalAperture=1.8,
                   focalLength=1, lensSize=0, pixelRadius=1,
                   transform="[.7071067811865476 -.7071067811865476 0 0 "
                             "0 0 1 0 -.7071067811865476 -.7071067811865476 0 0 0 6 0 1]")
    result += node("matte", "Shader", brdf='"ggx"', roughness=.7)
    return result + node("disks", "Geometry", filePath='"targets.ply"', shader='"matte"',
                         color="0 0 0", emission="4 4 4",
                         transform="[1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1]")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=Path("build/vxR"))
    parser.add_argument("--out", type=Path, default=Path("images/optics"))
    parser.add_argument("--measure-only", action="store_true")
    parser.add_argument("--iris", action="store_true", help="Compare curved rear and internal stops on Garden 44")
    args = parser.parse_args()
    root = args.out.resolve()
    root.mkdir(parents=True, exist_ok=True)
    if not args.measure_only:
        (root/"targets.ply").write_text(lights(FOCUS, FOCUS*.195, .002))
    results = {}
    runs = (("triplet", 46.22, 423.35), ("garden-44", 46.226135742, 501.578591615))
    if args.iris:
        runs = (("rear", 46.226135742, 449.544381898), ("internal", 46.226135742, 420.949423477),
                ("garden-44i", 46.219306558, 523.571688091))
    for name, width, gain in runs:
        stem = root / (name+"-focus-4k")
        if not args.measure_only:
            lens = Path("data/lenses", ("garden-44" if name in ("rear", "internal") else name)+".lens").resolve()
            view = scene(lens, width, gain)
            if args.iris:
                stop = "bladeCurvature = 0.8\n    "
                if name in ("internal", "garden-44i"):
                    stop += "stopZMM = 5.54\n    "
                view = view.replace("stopDiameterMM =", stop+"stopDiameterMM =")
                assert "bladeCurvature" in view
            stem.with_suffix(".vx").write_text(view)
            subprocess.run([args.exe, "-r", "-scene", stem.with_suffix(".vx"),
                            "--threads", "1", "--res", "3840x2160", "--seed", "271828",
                            "--samples", "4", "--detail", "0,1064,3840,32,2048",
                            "--no-denoise", "--accel", "bvh", "--out", stem.with_suffix(".png"),
                            "--stats-out", stem.with_suffix(".json")], check=True)
        results[name] = measure(stem, 2048, 16)
        print(name, "RMS radii in pixels", [round(p["rms_radius_px"], 3) for p in results[name]])
    (root/("iris.json" if args.iris else "focus.json")).write_text(json.dumps(results, indent=2, allow_nan=False)+"\n")
    if args.iris:
        assert abs(results["internal"][2]["sum_y"]/results["rear"][2]["sum_y"]-1) < .05
        return
    for a, b in zip(results["triplet"], results["garden-44"]):
        assert b["rms_radius_px"] < a["rms_radius_px"]
        assert abs(b["sum_y"]/a["sum_y"]-1) < .1


if __name__ == "__main__":
    main()
