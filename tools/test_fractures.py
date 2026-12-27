"""Optical controls for the engraving, independent of the external scan and HDRI."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np


def render(root, label, scene, workers=4):
    path = root / (label + ".vx")
    path.write_text(scene)
    subprocess.run([sys.argv[1] if len(sys.argv) > 1 else "./build/vxR", "-r", "-scene", path,
                    "--res", "192x108", "--samples", "8", "--threads", str(workers),
                    "--start-frame", "88", "--frame-count", "1", "--accel", "bvh",
                    "--seed", "271828", "--no-denoise", "--split-glass", "--quiet",
                    "--stats-out", path.with_suffix(".json"), "--out", path.with_suffix(".png")],
                   check=True, stdout=subprocess.DEVNULL)
    stats = json.loads(path.with_suffix(".json.88").read_text())
    assert stats["checks"]["all_ok"], stats["checks"]
    data = np.load(path.with_suffix(".0088.npy"))
    assert data.dtype == np.float64 and np.isfinite(data).all()
    return data


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    source = Path("scenes/glass_studio.vx").read_text()
    source = source.replace("../../../HDRI/pretoria_gardens_4k.exr", "sky.ppm")
    source = source.replace("lunar_court/rabbit_closed.ply", "dots.ply")
    source = source.replace("radius = 0.0035", "radius = 0.026")
    (root / "sky.ppm").write_bytes(b"P6\n16 8\n255\n" + bytes([100])*16*8*3)
    points = [f"{x} {y} 0" for x in range(-5, 6) for y in range(-5, 6)]
    (root / "dots.ply").write_text(
        f"ply\nformat ascii 1.0\nelement vertex {len(points)}\n"
        "property float x\nproperty float y\nproperty float z\n"
        "element face 0\nproperty list uchar int vertex_indices\nend_header\n"
        + "\n".join(points) + "\n")
    engraving = render(root, "glass", source)
    np.testing.assert_array_equal(engraving, render(root, "serial", source, 1))
    clear = source[:source.index('node\n{\nname = "rabbit_fractures"')] + source[source.index('node\n{\nname = "sky"'):]
    matched = source.replace("ior = 1.0\n    exteriorIor = 1.5", "ior = 1.5\n    exteriorIor = 1.5")
    empty = render(root, "empty", clear)
    np.testing.assert_array_equal(empty, render(root, "matched", matched))
    assert np.count_nonzero(empty != engraving) > 100
    dark = source.split('node\n{\nname = "sky"')[0]
    assert not render(root, "dark", dark).any()
    print("Fracture controls passed: index match, visible contrast, dark scene, worker consistency")

    physical = source.replace("shadowTransmit = 1", "glassAbsorption = 0.12 0.08 0.03")
    absorbed = render(root, "physical", physical)
    np.testing.assert_array_equal(absorbed, render(root, "physical_serial", physical, 1))
    clear_glass = render(root, "zero_loss", physical.replace("0.12 0.08 0.03", "0 0 0"))
    assert np.all(absorbed <= clear_glass + 1e-12)
    assert np.count_nonzero(absorbed < clear_glass) > 100
    assert not render(root, "unlit", physical.split('node\n{\nname = "sky"')[0]).any()

    # A nearly parallel bundle through a unit sphere. Two bounces isolate the
    # direct transmitted path to a tiny rectangular emitter behind it. Move
    # that emitter to the point predicted by Snell, well off the original ray.
    def probe(x, panel, sphere=True, absorption="0.12 0.08 0.03"):
        header = source.split('node\n{\nname = "persp"')[0].replace(
            "rayDepth = 16", "rayDepth = 2").replace("dollyEnd = 0.65", "dollyEnd = 0")
        shader = source[source.index('node\n{\nname = "glass"'):source.index('node\n{\nname = "fracture"')]
        host = f"""node
{{
name = "host"
type = "vxSphere"
active = "true"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1]
    radius = 1
    color = 255 255 255
    glassAbsorption = {absorption}
    shader = "glass"
}}
"""
        return header + f"""node
{{
name = "persp"
type = "vxCamera"
active = "true"
    transform = [0.7071067811865476 0 0.7071067811865476 0 0 1 0 0 -0.7071067811865476 0 0.7071067811865476 0 {x} 0 -4 1]
    thinLens = 1
    focusDistance = 4
    lensSize = 0.0
    horizontalAperture = 1.27
    verticalAperture = 1.7786
    focalLength = 1000000000.0
    pixelRadius = 0.0
}}

{shader}
{host if sphere else ""}
node
{{
name = "emitter"
type = "vxAreaLight"
active = "true"
    transform = [1 0 0 0 0 0 -1 0 0 1 0 0 {panel} 0 3 1]
    intensity = 2
    color = 255 255 255
    minX = -0.001
    maxX = 0.001
    minY = -0.001
    maxY = 0.001
    samples = 1
    castShadows = "true"
}}
"""

    white = render(root, "white", probe(0, 0, False))
    assert white.min() > 0
    sigma = np.array([.12, .08, .03])
    for x in (0, .50):
        i, t = np.arcsin(x), np.arcsin(x / 1.5)
        exit_angle = 2*t - i
        target = np.sin(exit_angle) - (3 - np.cos(exit_angle)) * np.tan(2 * (i - t))
        ci, ct = np.cos(i), np.cos(t)
        rs = (ci - 1.5 * ct) / (ci + 1.5 * ct)
        rp = (1.5 * ci - ct) / (1.5 * ci + ct)
        expected = (1 - (rs**2 + rp**2)/2)**2 * np.exp(-sigma * (2*ct))
        image = render(root, f"beam{x}", probe(x, target))
        np.testing.assert_allclose(image, white * expected, rtol=2e-8, atol=0)
    assert not render(root, "straight", probe(.50, .50)).any()
    # A first-surface reflection in air must be independent of the bulk tint.
    mirror = probe(0, 0).replace("0 0 3 1]", "0 0 -6 1]")
    np.testing.assert_allclose(render(root, "mirror", mirror), white * .04, rtol=2e-8)
    print("Glass passed normal and oblique Snell, Fresnel, RGB absorption and straight-ray rejection")

    # Closed facets must also leave the medium. The same parallel beam through
    # two flat faces travels exactly two units inside the material.
    slab = probe(.2, .2).replace('type = "vxSphere"', 'type = "vxGeometry"').replace(
        '    radius = 1\n', '    filePath = "cube.ply"\n')
    cube = """ply
format ascii 1.0
element vertex 8
property double x
property double y
property double z
element face 6
property list uchar int vertex_indices
end_header
-1 -1 -1
1 -1 -1
1 1 -1
-1 1 -1
-1 -1 1
1 -1 1
1 1 1
-1 1 1
4 0 3 2 1
4 4 5 6 7
4 0 1 5 4
4 1 2 6 5
4 2 3 7 6
4 3 0 4 7
"""
    (root / "cube.ply").write_text(cube)
    rgb = render(root, "parallel", slab)
    np.testing.assert_allclose(rgb, white * .96**2 * np.exp(-2*sigma), rtol=2e-8)
    # Instancing changes world path length without changing the local mesh.
    prototype = slab.replace('filePath = "cube.ply"', 'filePath = "cube.ply"\n    prototype = 1')
    for scale in (.5, 1., 1.5):
        placed = prototype + f"""
node
{{
name = "placed"
type = "vxInstance"
active = "true"
    source = "host"
    transform = [1 0 0 0 0 1 0 0 0 0 {scale} 0 0.1 0 0 1]
}}
"""
        actual = render(root, f"placed{scale}", placed)
        np.testing.assert_allclose(actual, white * .96**2 * np.exp(-2*scale*sigma), rtol=2e-8)
    print("Instanced glass passed world-space absorption at three thicknesses")
    (root / "open.ply").write_text(cube.replace("element face 6", "element face 5").split("4 3 0 4 7")[0])
    try:
        render(root, "open", slab.replace("cube.ply", "open.ply"))
    except subprocess.CalledProcessError as exc:
        assert exc.returncode > 0 and not (root / "open.0088.npy").exists()
    else:
        raise AssertionError("Open glass surface was accepted")
    print("Faceted glass passed thickness, interface transmission and open-shell rejection")
