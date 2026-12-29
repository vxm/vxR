"""Check opt-in copper patina on a small panel with a fixed directional light."""
from pathlib import Path
import math
import subprocess
import sys
import tempfile

from check_mesh_emission import node, panel, raw_pixels


binary = sys.argv[1] if len(sys.argv) > 1 else "./build/vxR"


def render(name, amount=None, *, metal="copper", x=0, workers=1, invalid=False,
           brdf="ggx", **settings):
    scene = "#vxR scene\n#format ascii 1.0\n"
    scene += node("settings", "RenderSettings", resolution="48 32", pixelSamples=2,
                  rayDepth=0, giMultiplier=1, numThreads=1)
    scene += node("camera", "Camera", focusDistance=6, thinLens=1, lensSize=0,
                  horizontalAperture=1.27, verticalAperture=1.7786, focalLength=10,
                  pixelRadius=0, transform="[.7071067811865476 -.7071067811865476 0 0 "
                  f"0 0 1 0 -.7071067811865476 -.7071067811865476 0 0 {x} 6 0 1]")
    fields = {} if metal is None else {"conductor": f'"{metal}"'}
    if amount is not None:
        fields["copperPatina"] = amount
    if brdf is None:
        fields.update(diffuseColor="175 90 63", diffuseCoeficent=.71)
    else:
        fields.update(brdf=f'"{brdf}"', roughness=.33)
    scene += node("finish", "Shader", **fields, **settings)
    scene += node("plate", "Geometry", filePath='"plate.ply"', shader='"finish"',
                  color="215 142 95", transform=f"[1 0 0 0 0 1 0 0 0 0 1 0 {x} 0 0 1]")
    scene += node("sun", "DirectLight", intensity=2.8, color="255 255 255",
                  orientation="-.25 -1 .30", samples=1, castShadows='"true"')
    source = root / f"{name}.vx"
    source.write_text(scene)
    proc = subprocess.run([binary, "-r", "-scene", source, "--threads", str(workers),
                           "--seed", "48", "--no-denoise", "--quiet", "--out", source.with_suffix(".png")],
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    raw = source.with_suffix(".npy")
    if invalid:
        assert proc.returncode > 0 and not raw.exists(), (name, proc.stdout)
        return
    assert proc.returncode == 0, proc.stdout
    assert max(raw_pixels(raw)) > 0, name
    return raw


with tempfile.TemporaryDirectory(prefix="vxR patina ") as tmp:
    root = Path(tmp)
    (root / "plate.ply").write_text(panel + "3 0 1 2\n3 0 2 3\n")
    plain = render("plain")
    assert plain.read_bytes() == render("zero", 0).read_bytes()
    legacy = render("legacy", metal=None, brdf=None)
    assert legacy.read_bytes() == render("legacy_zero", 0, metal=None, brdf=None).read_bytes()
    aged = render("aged", .8)
    assert aged.read_bytes() == render("parallel", .8, workers=2).read_bytes()
    assert max(abs(a-b) for a, b in zip(raw_pixels(aged), raw_pixels(plain))) > 1e-5
    # Translating the panel and camera together preserves the local pattern.
    moved = render("moved", .8, x=2)
    assert all(math.isclose(a, b, rel_tol=1e-9, abs_tol=1e-11)
               for a, b in zip(raw_pixels(aged), raw_pixels(moved)))
    render("full", 1)
    render("negative", -.01, invalid=True)
    render("high", 1.01, invalid=True)
    render("gold", .8, metal="gold", invalid=True)
    render("dielectric", .8, metal=None, invalid=True)
    render("scale", .8, albedoScale=0, invalid=True)
    render("wrong_model", .8, brdf="legacy", invalid=True)

    usgs = '"usgs"'
    assert plain.read_bytes() == render("usgs_zero", 0, patinaSpectrum=usgs).read_bytes()
    measured = render("usgs", .8, patinaSpectrum=usgs)
    parallel = render("usgs_parallel", .8, workers=2, patinaSpectrum=usgs)
    assert measured.read_bytes() == parallel.read_bytes()
    for reference in (plain, aged):
        assert max(abs(a-b) for a, b in zip(raw_pixels(measured), raw_pixels(reference))) > 1e-5

    # A disabled amount must still validate the selected spectrum and its host.
    render("unknown_spectrum", 0, patinaSpectrum='"unknown"', invalid=True)
    render("numeric_spectrum", 0, patinaSpectrum=1, invalid=True)
    render("usgs_gold", 0, metal="gold", patinaSpectrum=usgs, invalid=True)
    render("usgs_dielectric", 0, metal=None, patinaSpectrum=usgs, invalid=True)
    render("usgs_legacy", 0, brdf="legacy", patinaSpectrum=usgs, invalid=True)

print("Copper patina tests passed")
