"""Exercise mesh emission through the vxR CLI with generated panels and solids."""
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


def mesh(name, side, x, y, sx=1, sz=1, sy=1, **attrs):
    return node(name, "Geometry", filePath=f'"{side}.ply"', shader='"matte"', color="40 58 73",
                transform=f"[{sx} 0 0 0 0 {sy} 0 0 0 0 {sz} 0 {x} {y} 0 1]", **attrs)


# Look down at a small patch around the origin. The panel on the right
# subtends a large solid angle at the receiver but stays outside the frame.
def fixture(depth, focal, light_samples=None):
    scene = "#vxR scene\n#format ascii 1.0\n"
    options = {} if light_samples is None else {"meshLightSamples": light_samples}
    scene += node("settings", "RenderSettings", resolution="48 32", pixelSamples=2,
                  rayDepth=depth, giMultiplier=1, numThreads=-1, **options)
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


def check_facing(render, primary):
    strength = (.76, .65, .94)
    facing = " ".join(map(str, strength))
    light = mesh("source", "up", 0, 1, emission=energy, emissionFacing="0 0 0")
    assert render("facing_zero", light) == primary
    # Pinhole looking straight down. The last face still faces the camera,
    # but its interpolated shading normal points below the viewing horizon.
    gains = {}
    for side, mu, cosine in [("up", 1, 1), ("slope", .6, 1),
                             ("tilted", .6, .6), ("away", -.28, .6)]:
        light = mesh("source", side, 0, 1, emission=energy, emissionFacing=facing)
        actual = render("facing_" + side, light, focal=1e13)
        gains[side] = []
        for i, s in enumerate(strength):
            expected = 1 + 2 * s * (max(0, mu)**2 - (1 + cosine)**2 / 8)
            assert all(math.isclose(c, radiance[i] * expected, rel_tol=2e-12)
                       for c in actual[i::3]), (side, i, actual[i], expected)
            gains[side].append(statistics.mean(actual[i::3]) / radiance[i])

    # Gain is affine in positive mu squared. Integrate the measured line
    # exactly using its cosine-weighted moment over the geometric hemisphere,
    # 1/2 for aligned normals and (1 + .6)^2 / 8 for the tilted pair.
    for low, high, weight in [("slope", "up", (.5 - .36) / (1 - .36)),
                              ("away", "tilted", .32 / .36)]:
        for a, b in zip(gains[low], gains[high]):
            assert math.isclose(a + weight * (b - a), 1, rel_tol=0, abs_tol=2e-12)

    # The same angular law must reach other surfaces. This tiny offset
    # panel subtends a narrow cone at the receiver with mu near 0.6.
    def receiver(name, **attrs):
        panel = mesh("source", "down", 1.6, 1.2, 1e-5, 1e-5, emission=energy, **attrs)
        return render(name, floor + panel, depth=0, focal=1e8, light_samples=4)

    bare = receiver("receiver")
    shaped = receiver("receiver_facing", emissionFacing=facing)
    for i, gain in enumerate(gains["slope"]):
        assert min(bare[i::3]) > 0
        assert all(math.isclose(a * gain, b, rel_tol=3e-5) for a, b in zip(bare[i::3], shaped[i::3]))

    for i, value in enumerate(["-0.01 0 1", "0 1.01 1", ".5", "0 1 bad"]):
        light = mesh("source", "up", 0, 1, emission=energy, emissionFacing=value)
        render(f"bad_facing_{i}", light, invalid=True)
    render("facing_only", mesh("source", "up", 0, 1, emissionFacing=facing), invalid=True)
    mixed = mesh("source", "up", 0, 1, emission=energy, emissionFacing=facing,
                 emissionOpticalDepth="0 .1 0")
    render("facing_depth", mixed, invalid=True)


def planck_rgb(temperature):
    # Integrate the emitter against the CIE observer. D65 power is for
    # illuminated reflectors. The common Planck prefactor cancels in ratios.
    table = Path(__file__).resolve().parents[1] / "data/spectra/daylight.inc"
    samples = []
    for line in table.read_text().splitlines():
        if not line.startswith("{"):
            continue
        nm, x, y, z, _ = map(float, line.strip("{},").split(","))
        wavelength = nm * 1e-9
        exponent = 6.62607015e-34 * 299792458 / (1.380649e-23 * wavelength * temperature)
        weight = .5 if nm in (380, 780) else 1
        power = weight / (wavelength**5 * math.expm1(exponent))
        samples.append((x * power, y * power, z * power))
    x, y, z = map(math.fsum, zip(*samples))
    return ((12831 * x - 1974 * z) / 3959 - 329 * y / 214,
            (-851781 * x + 1648619 * y + 36519 * z) / 878810,
            (705 * x - 2585 * y) / 12673 + 705 * z / 667)


def mean_transmission(c, tau):
    # Integrate directly about the geometric normal. Simpson in polar
    # angle, periodic trapezoid in azimuth, zero beyond the shading horizon.
    steps = 512
    tilt = math.sqrt(1 - c*c)
    azimuth = [math.cos(math.tau * i / steps) for i in range(steps)]
    delta = math.pi / (2 * steps)
    terms = []
    for i in range(1, steps):
        n, t = math.cos(i * delta), math.sin(i * delta)
        cosines = (c * n + tilt * t * x for x in azimuth)
        ring = math.fsum(math.exp(-tau / mu) for mu in cosines if mu > 0) / steps
        terms.append((4 if i % 2 else 2) * 2 * n * t * ring)
    return delta * math.fsum(terms) / 3


def check_layer(render, primary):
    layer = "3200 2200 0.8"
    ratio = [s / h for s, h in zip(planck_rgb(2200), planck_rgb(3200))]
    diffuse = {c: mean_transmission(c, .8) for c in (1, .6)}
    for side, mu, c in [("up", 1, 1), ("slope", .6, 1), ("tilted", .6, .6), ("away", -.28, .6)]:
        source = mesh("source", side, 0, 1, emission=energy, emissionLayer=layer)
        pixels = render("layer_" + side, source, focal=1e13)
        direct = math.exp(-.8 / mu) if mu > 0 else 0
        for i, a in enumerate(ratio):
            gain = (a + (1 - a) * direct) / (a + (1 - a) * diffuse[c])
            expected = radiance[i] * gain
            assert all(math.isclose(p, expected, rel_tol=1e-8) for p in pixels[i::3]), (
                side, i, pixels[i], expected)
    equal = mesh("source", "tilted", 0, 1, emission=energy, emissionLayer="3200 3200 .8")
    assert render("isothermal", equal) == primary
    for i, value in enumerate(["0 2200 .8", "3200 -1 .8", "2200 3200 .8", "3200 2200 0",
                               "3200 2200 -1", "3200 1700 .8", "1700 1700 .8", "3200 2200",
                               "3200 nan .8", "3200 2200 inf"]):
        source = mesh("source", "up", 0, 1, emission=energy, emissionLayer=value)
        render(f"bad_layer_{i}", source, invalid=True)
    render("layer_only", mesh("source", "up", 0, 1, emissionLayer=layer), invalid=True)
    for field in ("emissionFacing", "emissionOpticalDepth"):
        source = mesh("source", "up", 0, 1, emission=energy, emissionLayer=layer, **{field: "0 .1 0"})
        render("layer_with_" + field, source, invalid=True)


def check_glass(render, dark):
    # The camera and lower panel are both three units from the centre. For
    # a glass ball of radius .75 and index 1.5 the paraxial focal length is
    # 1.125. The rays cross 1.8 units past the centre, before the lower panel.
    tint = (196, 226, 247)
    white = "255 255 255"
    glass = node("glass", "Shader", diffuseColor=white, diffuseCoeficent=0,
                 giCoeficent=0, giColorMultiplier=white, rayDepth=2,
                 reflectionRadius=0, reflectionCoefficent=.04, reflectionColorMultiplier=white,
                 refractionRadius=0, refractionSamples=1, refractionCoefficent=.96,
                 refractionColorMultiplier=white, sscSamples=0, sscRadius=0,
                 sscCoefficent=0, sscColorMultiplier=white)
    glass += node("ball", "Sphere", transform="[1 0 0 0 0 1 0 0 0 0 1 0 0 3 0 1]",
                  radius=.75, color=" ".join(map(str, tint)), shader='"glass"')
    colours = ((2, .25, .125), (.0625, .5, 1.5))

    def stripes(side, y):
        return "".join(mesh(f"stripe{i}", side, x, y, emission=" ".join(map(str, colour)))
                       for i, (x, colour) in enumerate(zip((1, -1), colours)))

    below = stripes("up", 0)
    above = stripes("down", 7)
    bare = render("pattern", below)
    assert bare == (colours[0] * 24 + colours[1] * 24) * 32
    assert render("behind", above) == dark
    assert render("one_interface", glass + below, split=True, depth=1) == dark
    transmitted = render("through", glass + below, split=True, depth=2)
    reflected = render("reflection", glass + above, split=True, depth=1)
    # The convex mirror preserves the pattern's orientation. The ball lens
    # reverses it. Each interface applies both the surface and shader tints.
    # At finite focal length even this narrow bundle is off normal. For each
    # of the two fixed film offsets, the ray's impact parameter is 3 sin(theta).
    # The chord has equal internal angles at entry and exit, hence equal F.
    def reflectance(row, col, sx, sy):
        x = math.tan(1.27 / 2) * (1 - 2 * row / 32) - sx / 96
        y = math.tan(1.7786 / 2) * (1 - 2 * col / 48) - sy / 64
        q = x*x + y*y
        sin2 = (3 / .75)**2 * q / (256**2 + q)
        ci, ct = math.sqrt(1 - sin2), math.sqrt(1 - sin2 / 1.5**2)
        return .5 * (((ci - 1.5*ct) / (ci + 1.5*ct))**2 +
                     ((1.5*ci - ct) / (1.5*ci + ct))**2)

    for pixel in range(48 * 32):
        row, col = divmod(pixel, 48)
        f = [reflectance(row, col, x, y) for x, y in ((.3, .7), (.7, .3))]
        for i, channel in enumerate(tint):
            scale = (channel / 256) * (255 / 256)
            k = 3 * pixel + i
            mirror = bare[k] * scale * statistics.mean(f)
            lens = bare[-3*(pixel+1) + i] * scale**2 * statistics.mean((1-v)**2 for v in f)
            assert math.isclose(reflected[k], mirror, rel_tol=1e-12), (k, reflected[k], mirror)
            assert math.isclose(transmitted[k], lens, rel_tol=1e-12), (k, transmitted[k], lens)


def ball_ply(duplicate=False):
    # Radially subdivide an octahedron. The 2,048 faces span four bake workers.
    ring = [(1, 0, 0), (0, 0, 1), (-1, 0, 0), (0, 0, -1)]
    vertices = ring + [(0, 1, 0), (0, -1, 0)]
    faces = [(4, (i + 1) % 4, i) for i in range(4)] + [(5, i, (i + 1) % 4) for i in range(4)]
    edges = {}

    def middle(i, j):
        key = min(i, j), max(i, j)
        if key not in edges:
            v = [x + y for x, y in zip(vertices[i], vertices[j])]
            length = math.hypot(*v)
            edges[key] = len(vertices)
            vertices.append(tuple(x / length for x in v))
        return edges[key]

    for _ in range(4):
        refined = []
        for a, b, c in faces:
            ab, bc, ca = middle(a, b), middle(b, c), middle(c, a)
            refined.extend([(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)])
        faces = refined
    if duplicate:
        faces.append(faces[0])
    header = panel.split("end_header")[0].replace("vertex 4", f"vertex {len(vertices)}")
    header = header.replace("face 2", f"face {len(faces)}")
    return (header + "end_header\n" + "".join(f"{x} {y} {z}\n" for x, y, z in vertices)
            + "".join(f"3 {a} {b} {c}\n" for a, b, c in faces))


def check_interior(render, root):
    (root / "ball.ply").write_text(ball_ply())

    def solid(path, scale=1, base="0 0 0", **attrs):
        # Scale about the eye to preserve the projected shape.
        return mesh("source", "ball", 0, 6 - 5 * scale, scale, scale, sy=scale, emission=base,
                    interiorEmission=energy, emissionMeanFreePath=path, **attrs)

    thick = render("thick", solid(1e-6), depth=0)
    thin = render("thin", solid(1e16), depth=0)
    medium = render("medium", solid(1), depth=0)
    assert render("workers", solid(1), depth=0, threads=4) == medium
    scaled = render("scaled", solid(2, scale=2), depth=0)
    assert all(math.isclose(a, b, rel_tol=1e-11) for a, b in zip(medium, scaled))
    larger = render("larger", solid(1, scale=2), depth=0)
    combined = render("combined", solid(1, base=energy), depth=0)
    assert all(math.isclose(a + b, c, rel_tol=1e-12) for a, b, c in zip(thick, medium, combined))
    # Unit sphere, unit curvature scale. The glaze transmits ~75% of
    # the interior alone, leaving the separate surface source unchanged.
    glazed = render("glazed", solid(1, base=energy, emissionCurvatureScale=1), depth=0)
    transmission = statistics.mean((g - s) / m for g, s, m in zip(glazed, thick, medium))
    assert math.isclose(transmission, .75, abs_tol=.02), transmission
    # A chord at cosine mu has length 2 R mu. For t = 2 R / mfp, the
    # diffuse integral of (1-exp(-t mu)) with weight 2 mu tends to 2t/3
    # for tiny t. The faceted sphere slightly underestimates the true radius.
    def diffuse(t):
        return 1 - 2 * (1 - (1 + t) * math.exp(-t)) / t**2

    for image, expected, tolerance in [(thick, 1, 1e-12), (thin, 4e-16 / 3, .01),
                                       (medium, diffuse(2), .01), (larger, diffuse(4), .01)]:
        for i, source in enumerate(radiance):
            ratio = statistics.mean(image[i::3]) / source
            assert math.isclose(ratio, expected, rel_tol=tolerance), (i, ratio, expected)

    valid = dict(emission="0 0 0", interiorEmission=energy, emissionMeanFreePath=1)
    # Check a receiver too. Interior-only sources must be sampled by both
    # paths, even when their separate surface radiance is exactly zero.
    shell = floor + mesh("source", "ball", 1.4, 2, emission=energy)
    body = floor + mesh("source", "ball", 1.4, 2, **valid)
    baseline = render("shell_light", shell, depth=0, samples=32, light_samples=4)
    receiver = render("body_light", body, depth=0, samples=32, light_samples=4)
    ratio = statistics.mean(receiver[::3]) / statistics.mean(baseline[::3])
    assert math.isclose(ratio, diffuse(2), rel_tol=.01), ratio

    for field in valid:
        incomplete = {key: value for key, value in valid.items() if key != field}
        render("missing_" + field, mesh("source", "ball", 0, 1, **incomplete), invalid=True)
    for i, value in enumerate([0, -1, "2 2 2", "one"]):
        bad = dict(valid, emissionMeanFreePath=value)
        render(f"path_{i}", mesh("source", "ball", 0, 1, **bad), invalid=True)
    for i, value in enumerate(["1 -1 1", "0.1", "1 0x 3"]):
        bad = dict(valid, interiorEmission=value)
        render(f"interior_{i}", mesh("source", "ball", 0, 1, **bad), invalid=True)
    for i, value in enumerate([0, -1, "one", "1 2"]):
        render(f"curvature_{i}", solid(1, emissionCurvatureScale=value), invalid=True)
    render("curvature_only", mesh("source", "ball", 0, 1, emission=energy,
                                 emissionCurvatureScale=1), invalid=True)
    render("open", mesh("source", "up", 0, 1, **valid), invalid=True)
    render("inverted", mesh("source", "ball", 0, 1, sx=-1, **valid), invalid=True, threads=4)
    (root / "duplicate.ply").write_text(ball_ply(duplicate=True))
    render("duplicated", mesh("source", "duplicate", 0, 1, **valid), invalid=True)


def check_queue(exe, root, primary, dark):
    # Editing only the source mesh must invalidate an untextured still.
    light = root / "light.ply"
    scene = root / "queued.vx"
    queue = root / "jobs.txt"
    out = root / "queued.png"
    queue.write_text(f'"{scene}" --out "{out}"\n')
    scene.write_text(fixture(0, 256) + mesh("source", "light", 0, 1, emission=energy))

    def resume(skipped, expected):
        proc = subprocess.run([exe, "--queue", queue, "--resume", "--seed", "271828",
                               "--threads", "1", "--no-denoise", "--quiet"],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        assert proc.returncode == 0 and ("Skipping completed" in proc.stdout) == skipped, proc.stdout
        assert raw_pixels(out.with_suffix(".npy")) == expected

    light.write_bytes((root / "up.ply").read_bytes())
    resume(False, primary)
    resume(True, primary)
    light.write_bytes((root / "down.ply").read_bytes())
    resume(False, dark)


def check(exe, root):
    front = "3 0 1 2\n3 0 2 3\n"
    (root / "up.ply").write_text(panel + front)
    (root / "down.ply").write_text(panel + "3 2 1 0\n3 3 2 0\n")
    header, vertices = panel.split("end_header\n")
    slope = "-.6 .8 -1\n-.6 .8 1\n.6 -.8 1\n.6 -.8 -1\n"
    (root / "slope.ply").write_text(header + "end_header\n" + slope + front)
    grazing = "-.01 1 -1\n-.01 1 1\n.01 -1 1\n.006 -1 -1\n"
    (root / "grazing.ply").write_text(header + "end_header\n" + grazing + front)
    normals = "property double nx\nproperty double ny\nproperty double nz\n"
    header = header.replace("element face", normals + "element face") + "end_header\n"
    for name, shape, normal in [("tilted", vertices, "0.8 0.6 0"), ("opposing", vertices, "0 -1 0"),
                                ("away", slope, "0.96 -0.28 0")]:
        points = "".join(f"{line} {normal}\n" for line in shape.splitlines())
        (root / f"{name}.ply").write_text(header + points + front)

    def render(name, objects, *, threads=1, samples=2, mis=True, depth=1, focal=256,
               split=False, invalid=False, light_samples=None):
        scene = root / f"{name}.vx"
        scene.write_text(fixture(depth, focal, light_samples) + objects)
        command = [exe, "-r", "-scene", scene, "--seed", "271828", "--threads", str(threads),
                   "--samples", str(samples), "--no-denoise", "--quiet", "--out", scene.with_suffix(".png")]
        if not mis:
            command.append("--no-mis")
        if split:
            command.append("--split-glass")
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
    # Even at grazing incidence a bare emitter has constant radiance. The
    # cosine belongs in the solid-angle PDF, never in this camera measurement.
    edge = mesh("source", "grazing", 0, 1, emission=energy, smoothAngle=60)
    assert render("grazing", edge, focal=1e5) == primary
    check_facing(render, primary)
    check_layer(render, primary)
    check_glass(render, dark)
    check_interior(render, root)
    check_queue(exe, root, primary, dark)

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
    assert render("one", lit, samples=128, depth=0, light_samples=1) == final
    four = render("four", lit, samples=128, depth=0, light_samples=4)
    divided_four = render("split_four", split, samples=128, depth=0, light_samples=4)
    bsdf = render("bsdf", lit, samples=128, depth=0, mis=False)
    assert render("bsdf_four", lit, samples=128, depth=0, mis=False, light_samples=4) == bsdf
    for i, count in enumerate([0, -1, 1.5, "four"]):
        render(f"count_{i}", lit, light_samples=count, invalid=True)
    for i in range(3):
        a = statistics.mean(final[i::3])
        for pixels, tolerance in [(direct, .01), (divided, .01), (four, .01),
                                  (divided_four, .01), (bsdf, .03)]:
            b = statistics.mean(pixels[i::3])
            assert math.isclose(a, b, rel_tol=tolerance), (i, a, b)
    variance = statistics.pvariance(final[::3]) / statistics.pvariance(bsdf[::3])
    variance_four = statistics.pvariance(four[::3]) / statistics.pvariance(bsdf[::3])
    assert 0 < variance_four < variance < 1, (variance_four, variance)
    print(f"Mesh emission passed. Mean red MIS {statistics.mean(final[::3]):.6g}, "
          f"MIS x4 {statistics.mean(four[::3]):.6g}, BSDF {statistics.mean(bsdf[::3]):.6g}, "
          f"variance ratios {variance:.4f} and {variance_four:.4f}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", default="./build/vxR")
    with tempfile.TemporaryDirectory(prefix="vxR mesh emission ") as tmp:
        check(parser.parse_args().exe, Path(tmp))
