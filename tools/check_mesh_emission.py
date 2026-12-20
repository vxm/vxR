"""Exercise mesh emission through the vxR CLI with generated two-triangle panels."""
import argparse
import ast
import math
from pathlib import Path
import statistics
import struct
import subprocess
import tempfile


def node(name, kind, **fields):
    body = "".join(f"    {key} = {value}\n" for key, value in fields.items())
    return f'\nnode\n{{\nname = "{name}"\ntype = "vx{kind}"\nactive = "true"\n{body}}}\n'


panel = """ply
format ascii 1.0
element vertex 4
property double x
property double y
property double z
element face 2
property list uchar int vertex_indices
end_header
-1 0 -1
-1 0 1
1 0 1
1 0 -1
"""
radiance = (4.25, 0.625, 0.03125)
energy = " ".join(map(str, radiance))


def mesh(name, side, x, y, sx=1, sz=1, **attrs):
    return node(name, "Geometry", filePath=f'"{side}.ply"', shader='"matte"', color="40 58 73",
                transform=f"[{sx} 0 0 0 0 1 0 0 0 0 {sz} 0 {x} {y} 0 1]", **attrs)


# Look down at a small patch around the origin. The panel on the right
# subtends a large solid angle at the receiver but stays outside the frame.
def fixture(depth, focal):
    scene = "#vxR scene\n#format ascii 1.0\n"
    scene += node("settings", "RenderSettings", resolution="48 32", pixelSamples=2,
                  rayDepth=depth, giMultiplier=1, numThreads=-1)
    scene += node("camera", "Camera", focusDistance=6, thinLens=1, lensSize=0,
                  horizontalAperture=1.27, verticalAperture=1.7786, focalLength=focal,
                  pixelRadius=0, transform="[.7071067811865476 -.7071067811865476 0 0 "
                  "0 0 1 0 -.7071067811865476 -.7071067811865476 0 0 0 6 0 1]")
    return scene + node("matte", "Shader", brdf='"ggx"', roughness=.7)


floor = node("floor", "Plane", planeType='"Y"', x=0, y=0, z=0, pointA="0 0 0",
             pointB="1 0 0", pointC="0 0 1", color="180 180 180", shader='"matte"')


def raw_pixels(path):
    # The renderer writes NPY v1 in host byte order. Check every channel
    # directly, including the values brighter than white.
    data = path.read_bytes()
    assert data[:8] == b"\x93NUMPY\x01\x00"
    start = 10 + int.from_bytes(data[8:10], "little")
    header = ast.literal_eval(data[10:start].decode("ascii"))
    assert header["shape"] == (32, 48, 3) and not header["fortran_order"]
    assert header["descr"] in ("<f8", ">f8")
    pixels = struct.unpack(f"{header['descr'][0]}{math.prod(header['shape'])}d", data[start:])
    assert all(math.isfinite(c) and c >= 0 for c in pixels)
    return pixels


def check(exe, root):
    front = "3 0 1 2\n3 0 2 3\n"
    (root / "up.ply").write_text(panel + front)
    (root / "down.ply").write_text(panel + "3 2 1 0\n3 3 2 0\n")
    header, vertices = panel.split("end_header\n")
    slope = "-.6 .8 -1\n-.6 .8 1\n.6 -.8 1\n.6 -.8 -1\n"
    (root / "slope.ply").write_text(header + "end_header\n" + slope + front)
    normals = "property double nx\nproperty double ny\nproperty double nz\n"
    header = header.replace("element face", normals + "element face") + "end_header\n"
    for name, normal in [("tilted", "0.8 0.6 0"), ("opposing", "0 -1 0")]:
        points = "".join(f"{line} {normal}\n" for line in vertices.splitlines())
        (root / f"{name}.ply").write_text(header + points + front)

    def render(name, objects, *, threads=1, samples=2, mis=True, depth=1, focal=256, invalid=False):
        scene = root / f"{name}.vx"
        scene.write_text(fixture(depth, focal) + objects)
        command = [exe, "-r", "-scene", scene, "--seed", "271828", "--threads", str(threads),
                   "--samples", str(samples), "--no-denoise", "--quiet", "--out", scene.with_suffix(".png")]
        if not mis:
            command.append("--no-mis")
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        output = scene.with_suffix(".npy")
        if invalid:
            assert result.returncode > 0 and not output.exists(), (name, result.stdout)
            return
        assert result.returncode == 0, (name, result.stdout)
        return raw_pixels(output)

    primary = render("front", mesh("source", "up", 0, 1, emission=energy))
    assert primary == radiance * (48 * 32), primary[:3]
    tabs = mesh("source", "up", 0, 1, emission=energy).replace("    emission", "\temission")
    assert render("tabs", tabs) == primary
    for name in ("a", "z"):
        pair = mesh(name, "up", 0, 1, emission=energy) + mesh("passive", "up", 0, 1)
        render("coincident_" + name, pair, invalid=True)
    dark = render("empty", floor)
    assert max(dark) == 0
    assert render("back", mesh("source", "down", 0, 1, emission=energy)) == dark
    assert render("absent", mesh("source", "up", 0, 1)) == dark
    assert render("zero", mesh("source", "up", 0, 1, emission="0 0 0")) == dark

    # Nearly parallel camera rays give known shading cosines across the panel.
    # A sloping face and a flat face with tilted shading normals should agree.
    # Winding controls visibility, even with reversed PLY normals.
    tau = (0, .375, 2.25)
    for side, mu in [("up", 1), ("tilted", .6), ("slope", .6), ("opposing", 1)]:
        light = mesh("source", side, 0, 1, emission=energy, emissionOpticalDepth=" ".join(map(str, tau)))
        actual = render("coated_" + side, light, focal=1e13)
        for i, t in enumerate(tau):
            expected = radiance[i] * math.exp(-t * (1 / mu - 1))
            assert all(math.isclose(c, expected, rel_tol=2e-12) for c in actual[i::3]), (
                side, i, expected, actual[i])

    for name, attrs in [("negative", dict(emission="1 -0.1 2")),
                        ("scalar", dict(emission="2")),
                        ("incomplete", dict(emission="2 1")),
                        ("malformed", dict(emission='"bright"')),
                        ("bad_number", dict(emission="2 nope 3")),
                        ("trailing", dict(emission="1 0 0 bad")),
                        ("suffix", dict(emission="1 2 3.1x")),
                        ("missing", dict(emission="")),
                        ("depth_only", dict(emissionOpticalDepth="1 2 3")),
                        ("depth_negative", dict(emission=energy, emissionOpticalDepth="0 0 -1")),
                        ("depth_scalar", dict(emission=energy, emissionOpticalDepth="2")),
                        ("depth_bad", dict(emission=energy, emissionOpticalDepth="1 nope 3")),
                        ("prototype", dict(prototype=1, emission=energy))]:
        render(name, floor + mesh("source", "up", 0, 0, **attrs), invalid=True)
    prototype = mesh("source", "up", 0, 0, prototype=1)
    copy = node("copy", "Instance", source='"source"', emission=energy,
                transform="[1 0 0 0 0 1 0 0 0 0 1 0 0 1 0 1]")
    render("instance", floor + prototype + copy, invalid=True)

    lit = floor + mesh("source", "down", 1.3, 2, 1, 1.8, emission=energy)
    # Halfway between the source and receiver, cover the entire cone.
    blocker = mesh("blocker", "down", .65, 1, .57, .98)
    assert render("blocked", lit + blocker, samples=16) == dark
    assert render("reversed", floor + mesh("source", "up", 1.3, 2, 1, 1.8, emission=energy)) == dark
    direct = render("lit", lit, samples=128)
    assert min(direct) > 0
    assert render("parallel", lit, threads=4, samples=128) == direct

    # Direct light survives the last bounce. Splitting the panel into two
    # unequal areas should also preserve the integral.
    split = floor + mesh("left", "down", .55, 2, .25, 1.8, emission=energy)
    split += mesh("right", "down", 1.55, 2, .75, 1.8, emission=energy)
    divided = render("split", split, samples=128, depth=0)
    final = render("last", lit, samples=128, depth=0)
    bsdf = render("bsdf", lit, samples=128, depth=0, mis=False)
    for i in range(3):
        a = statistics.mean(final[i::3])
        for pixels, tolerance in [(direct, .01), (divided, .01), (bsdf, .03)]:
            b = statistics.mean(pixels[i::3])
            assert math.isclose(a, b, rel_tol=tolerance), (i, a, b)
    variance = statistics.pvariance(final[::3]) / statistics.pvariance(bsdf[::3])
    assert variance < 1, variance
    print(f"Mesh emission passed. Mean red MIS {statistics.mean(final[::3]):.6g}, "
          f"BSDF {statistics.mean(bsdf[::3]):.6g}, variance ratio {variance:.4f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="./build/vxR")
    with tempfile.TemporaryDirectory(prefix="vxR mesh emission ") as tmp:
        check(parser.parse_args().exe, Path(tmp))
