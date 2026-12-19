"""Run from the checkout root with NumPy after building vxR."""
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np


binary = sys.argv[1] if len(sys.argv) > 1 else "./build/vxR"
sigma = np.array([0.125, 0.25, 0.375])

# Reuse the tiny scene's clock and render settings. Aim a pinhole camera down
# -Y at a plane, with no dome and a single point light below the camera slab.
# A long focal length makes the slab path length 2 to within 3e-14 while
# still probing all four XZ columns. No external image assets are required.
fixture = Path("scenes/ab_prims.vx").read_text().split('name = "persp"')[0] + """name = "persp"
type = "vxCamera"
active = "true"
    transform = [0.7071067811865476 -0.7071067811865476 0 0 0 0 1 0 -0.7071067811865476 -0.7071067811865476 0 0 0 6 0 1]
    thinLens = 1
    focusDistance = 6.0
    lensSize = 0.0
    horizontalAperture = 1.27
    verticalAperture = 1.7786
    focalLength = 10000000.0
    pixelRadius = 0.0
}

node
{
name = "matte"
type = "vxShader"
active = "true"
    brdf = "ggx"
    roughness = 0.7
}

node
{
name = "floor"
type = "vxPlane"
active = "true"
    planeType = "Y"
    x = 0
    y = 0
    z = 0
    pointA = 0 0 0
    pointB = 1 0 0
    pointC = 0 0 1
    color = 180 186 192
    shader = "matte"
}

node
{
name = "point"
type = "vxPointLight"
active = "true"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 3 1 0 1]
    intensity = 2.1
    color = 255 234 250
    samples = 1
    castShadows = "true"
    radius = 0.0
}
"""


def slab(extra="", lo="-1 2 -1", hi="1 4 1"):
    return f"""
node
{{
name = "slab"
type = "vxVolume"
active = "true"
    boundsMin = {lo}
    boundsMax = {hi}
    absorption = 0.125 0.25 0.375
    {extra}
}}
"""


def render(name, medium="", *, workers=2, invalid=False, samples=2):
    scene = root / f"{name}.vx"
    scene.write_text(fixture + medium)
    proc = subprocess.run([binary, "-r", "-scene", scene, "--res", "32x24", "--samples", str(samples),
                           "--threads", str(workers), "--seed", "42", "--no-denoise",
                           "--quiet", "--out", scene.with_suffix(".png")],
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    output = scene.with_suffix(".npy")
    if invalid:
        assert proc.returncode > 0 and not output.exists(), (name, proc.stdout)
        return
    if proc.returncode:
        raise RuntimeError(proc.stdout)
    rgb = np.load(output)
    assert rgb.shape == (24, 32, 3) and rgb.dtype == np.float64 and np.isfinite(rgb).all()
    return rgb


with tempfile.TemporaryDirectory(prefix="vxR fog ") as tmp:
    root = Path(tmp)
    clear = render("clear")
    assert (clear > 0).all()
    np.testing.assert_array_equal(render("off", slab("density = 0")), clear)
    uniform = render("uniform", slab())
    np.testing.assert_allclose(uniform, clear * np.exp(-2 * sigma), rtol=1e-12)

    # This slab intersects only shadow rays. The light is at (3,1,0).
    shadow = render("shadow", slab(lo="1 -1 -1", hi="2 2 1"))
    np.testing.assert_allclose(shadow, clear * np.exp(-sigma * np.sqrt(10) / 3), rtol=1e-6)
    behind = render("behind", slab(lo="4 -1 -1", hi="5 2 1"))
    np.testing.assert_array_equal(behind, clear)

    field = root / "density.txt"
    grid = slab(f'resolution = 2 2 2\n    densityFile = "{field.name}"')
    field.write_text("1 1 1 1\n1 1 1 1\n")
    np.testing.assert_allclose(render("constant", grid), uniform, rtol=1e-13)
    field.write_text("1 2 3 4\n5 6 7 8\n")
    stepped = render("stepped", grid)
    np.testing.assert_array_equal(stepped, render("single", grid, workers=1))
    # X varies fastest, then Y then Z. Each ray traverses two unit cells.
    for row, col, column in [(0, 0, 14), (0, -1, 12), (-1, 0, 6), (-1, -1, 4)]:
        np.testing.assert_allclose(stepped[row, col], clear[row, col] * np.exp(-column * sigma),
                                   rtol=1e-12)

    # The queue should notice a density edit even with an unchanged scene.
    queue = root / "fog.queue"
    queue.write_text(f'"{root}/stepped.vx" --out "{root}/resume.png"\n')
    command = [binary, "--queue", queue, "--res", "32x24", "--samples", "2", "--seed", "42",
               "--no-denoise", "--quiet", "--resume"]
    def resume():
        return subprocess.check_output(command, stderr=subprocess.STDOUT, text=True)
    resume()
    assert "Skipping completed" in resume()
    field.write_text("1 2 3 4\n5 6 7 9\n")
    assert "Skipping completed" not in resume()

    render("anisotropy", slab("scattering = 0.3 0.3 0.3\n    anisotropy = 1"), invalid=True)
    render("negative", slab("density = -1"), invalid=True)
    render("reversed", slab(lo="-1 5 -1"), invalid=True)
    field.write_text("1 1 1 1 1 1 1")
    render("truncated", grid, invalid=True)
    field.write_text("1 1 1 1 1 1 1 -1")
    render("negative_cell", grid, invalid=True)
print("Volume absorption tests passed")

# In a constant sky, conservative scattering must recover the sky radiance.
with tempfile.TemporaryDirectory(prefix="vxR furnace ") as tmp:
    root = Path(tmp)
    (root / "sky.ppm").write_bytes(b"P6\n16 8\n255\n" + bytes([180])*16*8*3)
    fixture = fixture.split('name = "matte"')[0] + """name = "sky"
type = "vxImage"
active = "true"
    imagePath = "sky.ppm"
    gain = 0
    gamma = 1
}

node
{
name = "dome"
type = "vxDome"
active = "true"
    imageNode = "sky"
    lightImageNode = "sky"
    intensity = 1
    radius = 1000
}
"""
    sky = render("sky").mean()
    assert sky > 0
    medium = slab("scattering = 0.45 0.45 0.45").replace("0.125 0.25 0.375", "0 0 0")
    first = render("first", medium)
    np.testing.assert_array_equal(first, render("explicit", medium.replace("scattering", "scatterOrders = 1\n    scattering")))
    deep = medium.replace("scattering", "scatterOrders = 12\n    scattering")
    result = render("deep", deep, samples=64)
    np.testing.assert_array_equal(result, render("serial", deep, workers=1, samples=64))
    print("Single and multiple relative to uniform sky", first.mean()/sky, result.mean()/sky)
    assert first.mean() < 0.95*sky
    assert abs(result.mean()/sky - 1) < 0.02
    for value in ("0", "1.5", "17"):
        render("invalid"+value, slab("scatterOrders = "+value), invalid=True)
