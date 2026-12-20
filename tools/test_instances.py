"""Compare instanced and baked triangle meshes. Run from the checkout with NumPy."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np


binary = sys.argv[1] if len(sys.argv) > 1 else "./build/vxR"
identity = "[1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1]"


def node(name, kind, **fields):
    body = "".join(f"    {key} = {value}\n" for key, value in fields.items())
    return f'\nnode\n{{\nname = "{name}"\ntype = "{kind}"\nactive = "true"\n{body}}}\n'


# Overhead camera and a grazing point light. Give the sloping triangle two
# windings so shadow rays from the floor can hit the underside.
fixture = "#vxR scene\n#format ascii 1.0\n"
fixture += node("settings", "vxRenderSettings", resolution="96 64", pixelSamples=2,
                rayDepth=0, giMultiplier=1, numThreads=-1)
fixture += node("camera", "vxCamera", focusDistance=6, thinLens=1, lensSize=0,
                horizontalAperture=1.27, verticalAperture=1.7786, focalLength=2.25,
                pixelRadius=0, transform="[.7071067811865476 -.7071067811865476 0 0 "
                "0 0 1 0 -.7071067811865476 -.7071067811865476 0 0 0 6 0 1]")
fixture += node("matte", "vxShader", brdf='"ggx"', roughness=.7)
fixture += node("key", "vxPointLight", color="255 245 239", intensity=6, samples=1,
                radius=0, castShadows='"true"', transform="[1 0 0 0 0 1 0 0 0 0 1 0 3 4 0 1]")
untextured = fixture
fixture += node("mapped", "vxShader", brdf='"ggx"', roughness=.35,
                textureFilter='"anisotropic"', albedoMap='"map.ppm"')
floor = node("ground", "vxPlane", planeType='"Y"', x=0, y=-.65, z=0,
             pointA="0 0 0", pointB="1 0 0", pointC="0 0 1", shader='"matte"',
             color="190 190 190")
mesh = """ply
format ascii 1.0
element vertex 3
property double x
property double y
property double z
property double u
property double v
element face 2
property list uchar int vertex_indices
end_header
-0.75 -0.16 -0.72 0 0
0 0 0.78 2 1
0.75 0.16 -0.72 4 0
3 0 1 2
3 2 1 0
"""

defaults = dict(color="220 105 74", shader='"matte"')
prototype = node("tile", "vxGeometry", prototype=1, filePath='"tile.ply"', **defaults)
# Inherit both defaults, override each independently, then override both.
placements = [
    ("[1 0 0 0 0 1 0 0 0 0 1 0 -1.5 0 -1 1]", {}),
    ("[0 0 -.8 0 0 1.25 0 0 1.2 0 0 0 1.5 0 -1 1]", dict(color="64 205 75")),
    ("[1.4 0 0 0 0 .8 0 0 0 0 .72 0 -1.5 .1 1 1]", dict(shader='"mapped"')),
    ("[0 0 1 0 0 .6 0 0 -.9 0 0 0 1.5 0 1 1]", dict(color="84 99 221", shader='"mapped"')),
]
instances = "".join(node(f"copy{i}", "vxInstance", source='"tile"', transform=m, **overrides)
                    for i, (m, overrides) in enumerate(placements))
baked = "".join(node(f"copy{i}", "vxGeometry", filePath='"tile.ply"', transform=m,
                     **{**defaults, **overrides}) for i, (m, overrides) in enumerate(placements))


def render(name, objects, *, workers=1, accel="bvh", invalid=False):
    scene = root / f"{name}.vx"
    scene.write_text(fixture + objects)
    result = subprocess.run([binary, "-r", "-scene", scene, "--accel", accel, "--seed", "48",
                             "--no-denoise", "--quiet", "--threads", str(workers),
                             "--out", root / f"{name}.png"], stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True)
    master = scene.with_suffix(".npy")
    if invalid:
        assert result.returncode > 0 and not master.exists(), (name, result.stdout)
        return
    assert result.returncode == 0, result.stdout
    pixels = np.load(master)
    assert pixels.dtype == np.float64 and np.isfinite(pixels).all()
    return pixels


with tempfile.TemporaryDirectory(prefix="vxR instances ") as tmp:
    root = Path(tmp)
    (root / "tile.ply").write_text(mesh)
    # High-frequency stripes in U exercise world-space texture footprints.
    (root / "map.ppm").write_bytes(b"P6\n16 2\n255\n" + bytes([255, 150, 93, 0, 40, 28]) * 16)
    reference = render("baked", baked)
    assert all(quadrant.max() > 0 for row in np.split(reference, 2) for quadrant in np.split(row, 2, axis=1))
    # Forward references must work, with no original tile showing at the origin.
    actual = render("placed", instances + prototype)
    np.testing.assert_allclose(actual, reference, rtol=1e-10, atol=1e-12)
    np.testing.assert_array_equal(actual, render("parallel", prototype + instances, workers=4))
    np.testing.assert_allclose(actual, render("flat", prototype + instances, accel="broadphase"),
                               rtol=1e-10, atol=1e-12)
    shadows = render("shadows", prototype + instances + floor)
    np.testing.assert_allclose(shadows, render("baked_shadows", baked + floor),
                               rtol=1e-10, atol=1e-12)
    # Look only at ground visible between the tiles. The reference alone
    # cannot detect a regression that turns off all shadow rays.
    bare = render("bare", floor)
    assert np.any((reference.max(axis=2) == 0) & (shadows.max(axis=2) < .8 * bare.max(axis=2)))

    for case, attrs in [
        ("missing_source", dict(source='"unknown"')),
        ("wrong_type", dict(source='"matte"')),
        ("missing_shader", dict(shader='"unknown"')),
        ("singular", dict(transform="[1 0 0 0 0 0 0 0 0 0 1 0 0 0 0 1]")),
        ("projective", dict(transform="[1 0 0 .1 0 1 0 0 0 0 1 0 0 0 0 1]")),
        ("incomplete", dict(transform="[1 0 0]")),
    ]:
        fields = dict(source='"tile"', transform=identity)
        fields.update(attrs)
        render(case, prototype + node("copy", "vxInstance", **fields), invalid=True)
    render("no_matrix", prototype + node("copy", "vxInstance", source='"tile"'), invalid=True)
    visible = node("tile", "vxGeometry", filePath='"tile.ply"', transform=identity, **defaults)
    render("not_prototype", visible + instances, invalid=True)
    (root / "tile.ply").write_text(mesh.replace("double u", "double a").replace("double v", "double b"))
    render("override_needs_uvs", prototype + instances, invalid=True)

    # A shared PLY is a queue dependency even when no material uses a texture.
    (root / "tile.ply").write_text(mesh)
    scene = root / "queued.vx"
    scene.write_text(untextured + prototype + node("copy", "vxInstance", source='"tile"', transform=identity))
    queue = root / "instances.queue"
    queue.write_text(f'"{scene}" --out "{root}/queued.png"\n')
    args = [binary, "--queue", queue, "--resume", "--seed", "48", "--threads", "1", "--no-denoise"]
    subprocess.check_output(args)
    original = scene.with_suffix(".npy").read_bytes()
    assert b"Skipping completed" in subprocess.check_output(args)
    (root / "tile.ply").write_text(mesh.replace("0.78", "0.28"))
    assert b"Skipping completed" not in subprocess.check_output(args)
    assert scene.with_suffix(".npy").read_bytes() != original

print("Mesh instance tests passed")
