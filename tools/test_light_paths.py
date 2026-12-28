"""Check camera-side RGB64 separation against the unmodified estimator."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np

from check_mesh_emission import fixture, floor, mesh, panel


BIN = Path(sys.argv[1] if len(sys.argv) > 1 else "build/vxR").resolve()
LAYERS = "diffuse specular transmission engraving subsurface emission volume".split()


def run(root, scene, name, *flags, workers=3, samples=12, filtered=False, paths=True):
    stem = root / name
    stem.with_suffix(".vx").write_text(scene)
    subprocess.run([BIN, "-r", "-scene", stem.with_suffix(".vx"), "--threads", str(workers),
                    "--res", "64x36", "--samples", str(samples), "--seed", "10293",
                    "--accel", "bvh", "--quiet", "--out", stem.with_suffix(".png"),
                    "--stats-out", stem.with_suffix(".json"),
                    *([] if filtered else ["--no-denoise"]),
                    *(["--light-paths"] if paths else []), *flags],
                   check=True, stdout=subprocess.DEVNULL)
    stats = json.loads(stem.with_suffix(".json").read_text())
    assert stats["checks"]["all_ok"] and stats["config"]["light_paths"] == paths
    if "--adaptive" in flags:
        assert stats["counters"]["ray_primary"] < 64 * 36 * samples

    def read(suffix):
        a = np.load(stem.with_suffix(suffix + ".npy"))
        assert a.dtype == np.float64 and a.shape == (36, 64, 3) and np.isfinite(a).all()
        return a

    raw = read("")
    if not paths:
        assert not stem.with_suffix(".reconstructed.npy").exists()
        return raw
    layers = {key: read("." + key) for key in LAYERS}
    rebuilt = read(".reconstructed")
    np.testing.assert_allclose(sum(layers.values()), raw, rtol=5e-13, atol=1e-13)
    if filtered:
        assert rebuilt.any() and stem.with_suffix(".exr").stat().st_size > 0
    else:
        np.testing.assert_allclose(rebuilt, raw, rtol=5e-13, atol=1e-13)
    return raw, layers


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    # An analytic area emitter, a matte/glossy mix and nonzero camera airlight.
    fog = Path("scenes/fog_area.vx").read_text().replace(
        "pixelRadius = 0", "pixelRadius = 1\n    glow = 0.06\n    glowSpread = 0.04")
    flags = ["--adaptive", "0.25"]
    raw, layers = run(root, fog, "fog", *flags, samples=128)
    assert all(layers[key].any() for key in ("diffuse", "specular", "volume"))
    np.testing.assert_array_equal(raw, run(root, fog, "ordinary", *flags, samples=128, paths=False))
    sand = fog.replace("ior = 1.5", "ior = 1.54\n    sandGrainSize = 0.08\n"
                                   "    sandRelief = 0.42\n    sandQuartzFraction = 0.6\n    sandSeed = 71")
    grains, dry = run(root, sand, "grains", workers=1)
    np.testing.assert_array_equal(grains, run(root, sand, "parallel", workers=4, paths=False))
    _, other = run(root, sand.replace("sandSeed = 71", "sandSeed = 72"), "changed")
    for key in ("diffuse", "specular"):
        assert np.count_nonzero(dry[key] != other[key]) > 100
    # The area panel can be directly visible. Remove it to isolate the grains.
    assert not run(root, sand.split('node\n{\nname = "key"')[0], "unlit_sand")[0].any()
    optical = sand.replace("focusDistance = 3.8", 'focusDistance = 3.8\n    lensModel = "triplet"\n'
                           '    stopDiameterMM = 5\n    apertureBlades = 7\n    sensorWidthMM = 76')
    focused, _ = run(root, optical, "optical", workers=1)
    assert focused.any()
    optics = json.loads((root / "optical.json").read_text())
    assert 0 < optics["counters"]["lens_blocked"] < optics["counters"]["ray_primary"]
    np.testing.assert_array_equal(focused, run(root, optical, "optical_mt", workers=3, paths=False))
    curved = optical.replace("apertureBlades = 7", "apertureBlades = 7\n    bladeCurvature = 0.8")
    rounded, _ = run(root, curved, "curved", workers=1)
    assert np.count_nonzero(focused != rounded) > 100
    np.testing.assert_array_equal(rounded, run(root, curved, "curved_mt", workers=2, paths=False))
    box = curved.replace('type = "vxCamera"', 'type = "vxCamera"\n    pixelFilter = "box"')
    boxed, _ = run(root, box, "box", workers=1)
    assert np.count_nonzero(boxed != rounded) > 100
    np.testing.assert_array_equal(boxed, run(root, box, "box_mt", workers=2, paths=False))
    legacy = curved.replace('type = "vxCamera"', 'type = "vxCamera"\n    pixelFilter = "legacy"')
    np.testing.assert_array_equal(rounded, run(root, legacy, "legacy", workers=1, paths=False))
    # A file-backed physical lens must reproduce the original rays, even
    # with curved blades, vignetting, pixel jitter and multiple workers.
    lens = root / "objective.lens"
    lens.write_text(Path("data/lenses/triplet.lens").read_text())
    external = box.replace('lensModel = "triplet"', 'lensModel = "spherical"\n'
                           '    lensFile = "objective.lens"')
    np.testing.assert_array_equal(boxed, run(root, external, "external", workers=2, paths=False))
    lens.write_text(Path("data/lenses/garden-44.lens").read_text())
    garden, _ = run(root, external, "four", workers=1)
    assert garden.any() and np.count_nonzero(garden != boxed) > 100
    np.testing.assert_array_equal(garden, run(root, external, "four_mt", workers=2, paths=False))
    inside = external.replace("stopDiameterMM = 5", "stopDiameterMM = 3\n    stopZMM = 5.54")
    pupil, _ = run(root, inside, "iris", workers=1)
    assert pupil.any() and np.count_nonzero(pupil != garden) > 100
    np.testing.assert_array_equal(pupil, run(root, inside, "iris_mt", workers=2, paths=False))
    full = inside.replace("stopZMM = 5.54", 'stopZMM = 5.54\n    pupilSampling = "full"')
    assert run(root, full, "full_pupil", workers=1, paths=False).any()
    def blocked(name):
        return json.loads((root / f"{name}.json").read_text())["counters"]["lens_blocked"]
    assert 0 < blocked("iris") < blocked("full_pupil")
    # Plano-convex element with a planar exit and a rear air gap.
    lens.write_text("1 27 1.53 14\n4 0 1 14\n")
    assert run(root, external, "plano", paths=False).any()
    for invalid in ("", "0 20 1.5 14\n", "0 20 1.5 14\n3 -20 1.5 14\n",
                    "0 6 1.5 14\n3 -20 1 14\n", "0 20 1.5 14\n1 -20 1 14\n",
                    "0 -20 1.5 14\n4 -20 1 14\n", "0 20 1.5 14 extra\n4 -20 1 14\n",
                    "0 20 nan 14\n4 -20 1 14\n"):
        lens.write_text(invalid)
        result = subprocess.run([BIN, "-r", "-scene", root/"four.vx", "--threads", "1", "--quiet",
                                 "--res", "8x8", "--samples", "1", "--out", root/"invalid.png"],
                                capture_output=True, text=True)
        assert result.returncode == 1 and "objective.lens" in result.stdout+result.stderr
    circular = optical.replace("apertureBlades = 7", "apertureBlades = 0")
    np.testing.assert_array_equal(run(root, circular, "circle", paths=False),
                                  run(root, curved.replace("bladeCurvature = 0.8", "bladeCurvature = 1"),
                                      "rounded_circle", paths=False))
    for rough in (0, 1):
        wax = fog[:fog.index('node\n{\nname = "ground"')] + fog[fog.index('node\n{\nname = "ball"'):]
        wax = wax.replace("ior = 1.5", f"ior = 1.5\n    subsurfaceMeanFreePath = 0.05\n"
                                     f"    roughBoundary = {rough}\n    subsurfaceGuides = 1")
        _, layers = run(root, wax, f"wax{rough}", filtered=True)
        assert layers["subsurface"].any()

    # An emitter is emitted light in the camera, but diffuse plus specular
    # when the same panel illuminates a GGX receiver.
    (root / "up.ply").write_text(panel + "3 0 1 2\n3 0 2 3\n")
    (root / "down.ply").write_text(panel + "3 2 1 0\n3 3 2 0\n")
    light = fixture(1, 256, 4) + mesh("panel", "up", 0, 1, emission="4 2 1")
    direct, layers = run(root, light, "emitter")
    assert direct.any()
    np.testing.assert_array_equal(direct, layers["emission"])
    lit = fixture(1, 256, 4) + floor + mesh("panel", "down", 1.3, 2, emission="4 2 1")
    _, layers = run(root, lit, "lit")
    assert layers["diffuse"].any() and layers["specular"].any() and not layers["emission"].any()

    # Synthetic cloudy sky and laser sites, independent of the scan and HDRI.
    glass = Path("scenes/glass_studio.vx").read_text().replace("end = 180", "end = 1")
    glass = "\n".join(line for line in glass.splitlines() if "dolly" not in line)
    glass = glass.replace("../../../HDRI/pretoria_gardens_4k.exr", "sky.ppm")
    glass = glass.replace("lunar_court/rabbit_closed.ply", "sites.ply")
    glass = glass.replace("radius = 0.0035", "radius = 0.026")
    glass = glass.replace("shadowTransmit = 1", "glassAbsorption = 0.3 0.1 0.05")
    glass = glass.split('node\n{\nname = "backdrop"')[0]  # expose the sky to primary rays
    (root / "sky.ppm").write_bytes(b"P6\n16 8\n255\n" + bytes([140, 150, 200]) * 128)
    sites = [f"{x} {y} 0" for x in range(-5, 6) for y in range(-5, 6)]
    (root / "sites.ply").write_text(
        f"ply\nformat ascii 1.0\nelement vertex {len(sites)}\n"
        "property float x\nproperty float y\nproperty float z\n"
        "element face 0\nproperty list uchar int vertex_indices\nend_header\n"
        + "\n".join(sites) + "\n")
    raw, layers = run(root, glass, "split", "--split-glass")
    assert all(layers[key].any() for key in ("engraving", "specular", "transmission", "emission"))
    np.testing.assert_array_equal(raw, run(root, glass, "combined", "--split-glass", paths=False))
    serial, single = run(root, glass, "serial", "--split-glass", workers=1, filtered=True)
    np.testing.assert_array_equal(raw, serial)
    for key in LAYERS:
        np.testing.assert_array_equal(layers[key], single[key])
    # Cross a worker span with a budget that switches the film sampler from
    # a two-point pattern to jittered positions. Check both sides exactly.
    low, low_parts = run(root, glass, "low", "--split-glass", samples=2)
    detail, parts = run(root, glass, "detail", "--split-glass", "--detail", "15,9,31,18,12",
                        workers=4, samples=2)
    selected = np.s_[9:27, 15:46]
    low[selected] = raw[selected]
    np.testing.assert_array_equal(detail, low)
    for key in LAYERS:
        low_parts[key][selected] = layers[key][selected]
        np.testing.assert_array_equal(parts[key], low_parts[key])
    stats = json.loads((root / "detail.json").read_text())
    assert stats["counters"]["ray_primary"] == 64*36*2 + 31*18*10
    assert stats["config"]["detail"] == dict(x=15, y=9, width=31, height=18, samples=12)
    matched = glass.replace("ior = 1.0\n    exteriorIor = 1.5", "ior = 1.5\n    exteriorIor = 1.5")
    assert not run(root, matched, "matched", "--split-glass")[1]["engraving"].any()
    assert run(root, glass, "roulette", "--no-mis")[1]["engraving"].any()
    print("Light paths passed RGB64 reconstruction, unchanged sampling, worker and optical controls")
