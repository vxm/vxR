"""Render a small height map against an independent PLY and test self-shadowing."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np


binary = sys.argv[1] if len(sys.argv) > 1 else "./build/vxR"


def node(name, kind, **fields):
    body = "".join(f"    {k} = {v}\n" for k, v in fields.items())
    return f'\nnode\n{{\nname = "{name}"\ntype = "{kind}"\nactive = "true"\n{body}}}\n'


scene = "#vxR scene\n#format ascii 1.0\n"
scene += node("settings", "vxRenderSettings", resolution="64 48", pixelSamples=2,
              rayDepth=0, giMultiplier=1, numThreads=1)
scene += node("camera", "vxCamera", focusDistance=6, thinLens=1, lensSize=0,
              horizontalAperture=1.27, verticalAperture=1.7786, focalLength=2.25,
              pixelRadius=0, transform="[.7071067811865476 -.7071067811865476 0 0 "
              "0 0 1 0 -.7071067811865476 -.7071067811865476 0 0 0 6 0 1]")
scene += node("light", "vxPointLight", color="255 255 255", intensity=6, samples=1,
              radius=0, castShadows='"true"', transform="[1 0 0 0 0 1 0 0 0 0 1 0 3 2 0 1]")
scene += node("stone", "vxShader", brdf='"ggx"', roughness=.7, albedoMap='"stone.ppm"')
surface = dict(shader='"stone"', color="186 174 145")
offset = "[1 0 0 0 0 1 0 0 0 0 1 0 .25 .25 .125 1]"
height = node("sand", "vxHeightField", filePath='"sand.vxh"', size="4 2", **surface)
ramp = node("sand", "vxHeightField", filePath='"sand.vxh"', size="4 2",
            heightScale=2, transform=offset, **surface)
reference = node("sand", "vxGeometry", filePath='"ramp.ply"', transform=offset, **surface)


def render(name, obj, workers=1, invalid=False):
    path = root / f"{name}.vx"
    path.write_text(scene + obj)
    proc = subprocess.run([binary, "-r", "-scene", path, "--threads", str(workers),
                           "--seed", "48", "--no-denoise", "--quiet", "--out", path.with_suffix(".png")],
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    raw = path.with_suffix(".npy")
    if invalid:
        assert proc.returncode > 0 and not raw.exists(), (name, proc.stdout)
        return
    assert proc.returncode == 0, proc.stdout
    image = np.load(raw)
    assert image.dtype == np.float64 and np.isfinite(image).all()
    return image


with tempfile.TemporaryDirectory(prefix="vxR height field ") as tmp:
    root = Path(tmp)
    data = root / "sand.vxh"
    (root / "stone.ppm").write_bytes(b"P6\n2 2\n255\n" + bytes(range(64, 256, 16)))
    # y = x/4 + z/8. Distinct slopes per sample on the two axes, and
    # a different triangulation from the six samples in the height field.
    (root / "ramp.ply").write_text("""ply
format ascii 1.0
element vertex 4
property double x
property double y
property double z
property double u
property double v
element face 2
property list uchar int vertex_indices
end_header
-2 -.625 -1 0 0
2 .375 -1 1 0
-2 -.375 1 0 1
2 .625 1 1 1
3 0 2 1
3 1 2 3
""")
    expected = render("ply", reference)
    assert expected.max() > 0
    payload = b"VXH1 3 2\n" + (np.array([-5, -1, 3, -3, 1, 5], dtype="<f8") / 16).tobytes()
    data.write_bytes(payload)
    actual = render("ramp", ramp)
    np.testing.assert_allclose(actual, expected, rtol=1e-10, atol=1e-12)
    np.testing.assert_array_equal(actual, render("workers", ramp, workers=2))

    # A voxel floor below the map must not snap the terrain to its surface.
    grid = node("below", "vxGrid", resolution=16, size=8, fill='"box"', studs=0,
                transform="[1 0 0 0 0 1 0 0 0 0 1 0 0 -5 0 1]", **surface)
    above = render("grid", ramp + grid)
    np.testing.assert_array_equal(actual[18:30, 24:40], above[18:30, 24:40])

    # Inverse-transpose normals and winding must survive an X reflection
    # combined with independent horizontal and vertical scales.
    mirror = "[-.75 0 0 0 0 .5 0 0 0 0 1.25 0 .25 .25 .125 1]"
    mirrored = render("mirrored", ramp.replace(offset, mirror))
    ply = (root / "ramp.ply").read_text()
    (root / "inverted.ply").write_text(ply.replace("3 0 2 1", "3 0 1 2").replace("3 1 2 3", "3 1 3 2"))
    inverted = render("inverted", reference.replace("ramp.ply", "inverted.ply").replace(offset, mirror))
    assert inverted.max() > 0
    np.testing.assert_allclose(mirrored, inverted, rtol=1e-10, atol=1e-12)

    # A narrow ridge blocks light from +X on flat ground well beyond
    # its sloping faces. Reuse the same scene and asset path on resume.
    samples = np.zeros((2, 9), dtype="<f8")
    data.write_bytes(b"VXH1 9 2\n" + samples.tobytes())
    lit = render("floor", height)
    queue = root / "floor.queue"
    queue.write_text(f'"{root}/floor.vx" --out "{root}/check.png"\n')
    args = [binary, "--queue", queue, "--resume", "--seed", "48", "--threads", "1", "--no-denoise"]
    subprocess.check_output(args)
    assert b"Skipping completed" in subprocess.check_output(args)
    samples[:, 4] = 1.25
    data.write_bytes(b"VXH1 9 2\n" + samples.tobytes())
    assert b"Skipping completed" not in subprocess.check_output(args)
    shadow = np.load(root / "check.npy")
    band = np.s_[20:28, 42:48]
    assert np.all(lit[band] > 0) and np.all(shadow[band] == 0)
    assert shadow.max() > 0

    for name, bad in [
        ("signature", b"VXH2" + payload[4:]),
        ("width", b"VXH1 1 6\n" + payload[9:]),
        ("overflow", b"VXH1 4294967296 4294967296\n"),
        ("truncated", payload[:-1]),
        ("trailing", payload + b"x"),
        ("nonfinite", payload[:-8] + np.array([np.nan], dtype="<f8").tobytes()),
    ]:
        data.write_bytes(bad)
        render(name, ramp, invalid=True)
    data.write_bytes(payload)
    render("size", ramp.replace("size = 4 2", "size = 0 2"), invalid=True)
    render("missing", ramp.replace("sand.vxh", "missing.vxh"), invalid=True)
    render("singular", ramp.replace(offset, "[1 0 0 0 0 0 0 0 0 0 1 0 0 0 0 1]"), invalid=True)
    render("projective", ramp.replace(offset, "[1 0 0 .1 0 1 0 0 0 0 1 0 0 0 0 1]"), invalid=True)

print("Height field tests passed")
