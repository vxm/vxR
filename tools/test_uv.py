"""Small end-to-end UV checks using NumPy and no external image assets."""
from pathlib import Path
import subprocess
import tempfile
import numpy as np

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
    MAP
}

node
{
name = "surface"
type = "vxGeometry"
active = "true"
    filePath = "triangle.ply"
    transform = [1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1]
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


def mesh(u, v, names=("u", "v")):
    # Interleaved properties catch importers that assume XYZUV order.
    (root/"triangle.ply").write_text(f"""ply
format ascii 1.0
element vertex 3
property double x
property double {names[0]}
property double y
property double {names[1]}
property double z
element face 1
property list uchar int vertex_indices
end_header
-2 {u} 0 {v} -2
0 {u} 0 {v} 2
2 {u} 0 {v} -2
3 0 1 2
""")


def render(name, source, invalid=False, threads=1):
    scene = root/(name+".vx")
    scene.write_text(source)
    proc = subprocess.run(["./build/vxR", "-r", "-scene", scene, "--res", "32x24",
                           "--samples", "2", "--no-denoise", "--seed", "42", "--quiet",
                           "--threads", str(threads), "--out", root/(name+".png")],
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if invalid:
        assert proc.returncode > 0 and not scene.with_suffix(".npy").exists()
        return
    assert proc.returncode == 0, proc.stdout
    a = np.load(scene.with_suffix(".npy"))
    assert a.dtype == np.float64 and np.isfinite(a).all()
    return a


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    path = root/"map.ppm"
    pixels = b"P6\n2 2\n255\n"+bytes([255]*3+[0]*3+[128]*3+[0]*3)
    path.write_bytes(pixels)
    mapped = fixture.replace("MAP", 'albedoMap = "map.ppm"')
    mesh(.25, .75)
    white = render("white", fixture.replace("MAP",""))
    black = render("black", fixture.replace("MAP","").replace("180 186 192","0 0 0"))
    assert np.all(white > black)
    np.testing.assert_allclose(render("top", mapped), white, atol=1e-12)
    mesh(-.25, 1.75, ("s","t"))
    np.testing.assert_allclose(render("wrapped", mapped), black, atol=1e-12)
    mesh(.25, .25, ("texture_u","texture_v"))
    gray = render("gray", mapped)
    np.testing.assert_allclose(gray, black+(white-black)*((128/255+.055)/1.055)**2.4, atol=1e-12)
    np.testing.assert_array_equal(gray, render("parallel", mapped, threads=3))
    rough = render("rough", fixture.replace("MAP", 'roughnessMap = "map.ppm"'))
    fixed = render("fixed", fixture.replace("MAP","").replace("0.7\n", str(128/255)+"\n"))
    np.testing.assert_allclose(rough, fixed, atol=1e-12)
    mesh(0, .75)
    np.testing.assert_allclose(render("seam", mapped), (white+black)/2, atol=1e-12)
    render("missing", mapped.replace("map.ppm","missing.ppm"), invalid=True)
    mesh(.25,.25,("u","other"))
    render("broken", mapped, invalid=True)
    mesh(.25,.25,("confidence","intensity"))
    render("unmapped", mapped, invalid=True)
    mesh(.25,.25)
    queue = root/"test.queue"
    queue.write_text(f'"{root}/gray.vx" --out "{root}/resume.png"\n')
    def resume():
        return subprocess.check_output(["./build/vxR","--queue",queue,"--resume","--res","32x24",
                                        "--samples","2","--seed","42","--quiet"], text=True)
    resume()
    assert "Skipping completed" in resume()
    path.write_bytes(pixels[:-1]+bytes([128]))
    assert "Skipping completed" not in resume()
    mesh(.5,.25)
    assert "Skipping completed" not in resume()
    print("UV tests passed")

    # Odd-sized image, minified well past the last level. A white stripe
    # across the top averages to 1/3 in linear light. A footprint long only
    # in U must preserve that stripe when it is constant along the long axis.
    path.write_bytes(b"P6\n5 3\n255\n"+bytes([255]*15+[0]*30))
    tri = mapped.replace("albedoMap", 'textureFilter = "trilinear"\n    albedoMap')
    aniso = tri.replace("trilinear", "anisotropic")
    render("unknown", tri.replace("trilinear", "invalid"), invalid=True)

    def stretch(u, v):
        mesh(0, 0)
        p = root/"triangle.ply"
        s = p.read_text().replace("-2 0 0 0 -2", f"-2 {-u} 0 {5/6-v} -2")
        s = s.replace("0 0 0 0 2", f"0 0 0 {5/6+v} 2")
        s = s.replace("2 0 0 0 -2", f"2 {u} 0 {5/6-v} -2")
        p.write_text(s)

    stretch(1e10, 1e10)
    for name, scene in (("iso", tri), ("oblique", aniso)):
        np.testing.assert_allclose(render(name, scene), black+(white-black)/3, atol=1e-11)
    stretch(3e7, 0)
    np.testing.assert_allclose(render("long", tri), black+(white-black)/3, atol=1e-11)
    directional = render("directional", aniso)
    np.testing.assert_allclose(directional, white, atol=1e-10)
    np.testing.assert_array_equal(directional, render("workers", aniso, threads=3))
    print("Texture filter tests passed")
