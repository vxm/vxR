"""Scatter river pebbles for a Garden still and a small, portable vxInstance test.

Run python3 tools/instance_garden.py [--count 1000]. The standalone scene
only needs its four generated PLY files. If the painted Garden has already
been generated, the same stones also appear in a copy of its opening pose.
"""
import argparse
from collections import defaultdict
from io import StringIO
from math import cos, floor, hypot, sin, sqrt, tau
from pathlib import Path
from random import Random
import re

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "images/instances"
GARDEN = ROOT / "images/filter/stable_dolly.vx"
GROUND = -0.7
HEADER = "#vxR scene\n#format ascii 1.0\n"
IDENTITY = "1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1"


def node(name, kind, **attrs):
    def value(v):
        if isinstance(v, str):
            return f'"{v}"'
        if isinstance(v, tuple):
            return " ".join(map(str, v))
        return str(v)

    body = [f"name = \"{name}\"", f"type = \"vx{kind}\"", 'active = "true"']
    for key, item in attrs.items():
        text = f"[{item}]" if key == "transform" else value(item)
        body.append(f"    {key} = {text}")
    return "\nnode\n{\n" + "\n".join(body) + "\n}\n"


def sphere():
    """Subdivide an octahedron, welding midpoint vertices across face edges."""
    vertices = [(1, 0, 0), (0, 0, -1), (-1, 0, 0), (0, 0, 1), (0, 1, 0), (0, -1, 0)]
    faces = [(4, i, (i+1) % 4) for i in range(4)] + [(5, (i+1) % 4, i) for i in range(4)]
    for _ in range(4):
        edges = {}

        def split(i, j):
            edge = min(i, j), max(i, j)
            if edge not in edges:
                p = [u + v for u, v in zip(vertices[i], vertices[j])]
                length = hypot(*p)
                edges[edge] = len(vertices)
                vertices.append(tuple(a / length for a in p))
            return edges[edge]

        refined = []
        for a, b, c in faces:
            d, e, f = split(a, b), split(b, c), split(c, a)
            refined.extend(((a, d, f), (d, b, e), (f, e, c), (d, e, f)))
        faces = refined
    return vertices, faces


def pebble(index, vertices, faces):
    """Vary the silhouette, flattened sides and eroded edges in object space."""
    rng = Random(811 + index)
    width, height = rng.uniform(.68, .98), rng.uniform(.39, .72)
    exponent = rng.uniform(2.0, 2.85)
    waves = [(rng.uniform(-k, k), rng.uniform(-k, k), rng.uniform(-k, k),
              rng.random() * tau, amp)
             for k, amp in ((3, .115), (5, .085), (8, .041), (16, .017), (28, .009))]
    points = []
    for x, y, z in vertices:
        rough = sum(amp * sin(a*x + b*y + c*z + phase) for a, b, c, phase, amp in waves)
        r = (1 + rough) / sum(abs(v)**exponent for v in (x, y, z))**(1 / exponent)
        points.append((r*x, height*r*y, width*r*z))
    base = min(y for x, y, z in points)
    radius = max(hypot(x, z) for x, y, z in points)
    # Rotate only around Y. Every copy still touches the floor and fits the
    # unit footprint used for separation, even at a different scale.
    path = OUT / f"pebble{index}.ply"
    with StringIO() as stream:
        stream.write(f"ply\nformat ascii 1.0\nelement vertex {len(points)}\n"
                     "property double x\nproperty double y\nproperty double z\n"
                     f"element face {len(faces)}\nproperty list uchar int vertex_indices\nend_header\n")
        for x, y, z in points:
            stream.write(f"{x/radius:.15g} {(y-base)/radius:.15g} {z/radius:.15g}\n")
        for a, b, c in faces:
            stream.write(f"3 {a} {b} {c}\n")
        # Changing the number of placements should keep the four disk BVHs hot.
        text = stream.getvalue()
        if not path.exists() or path.read_text() != text:
            path.write_text(text)


def placements(count):
    """Pack the large stones first and fill the gaps with smaller grains."""
    rng = Random(271828)
    scale = min(1.65, sqrt(1000 / count))
    cell = .052 * scale
    occupied = defaultdict(list)
    # Keep clear of the brass floor wires, voxel blocks and both sculptures.
    rings = (2.377, 2.402, 2.994, 3.004, 3.095)
    for i in range(count):
        radius = scale * (.005 + .046 * (1 - i/count)**8)
        for _ in range(2000):
            z = rng.uniform(-3.36 + radius, -1.52 - radius)
            center = .84 + .35 * sin(3.4*(z + 2.47))
            x = rng.gauss(center, .18 + .09 * cos(8*z))
            if not .26 + radius < x < 1.39 - radius:
                continue
            if x + radius > .77 and z - radius < -2.71:
                continue
            distance = hypot(x + .265, z)
            if any(abs(distance - ring) < .010 + radius for ring in rings):
                continue
            ix, iz = floor(x/cell), floor(z/cell)
            if any((x-p)**2 + (z-q)**2 < (radius+r)**2
                   for a in range(ix-2, ix+3) for b in range(iz-2, iz+3)
                   for p, q, r in occupied.get((a, b), ())):
                continue
            occupied[ix, iz].append((x, z, radius))
            yield x, z, radius
            break
        else:
            raise RuntimeError(f"Could not fit pebble {i} of {count}")


def instances(count, shared=True):
    rng = Random(985)
    palette = [(34, 33, 30), (61, 52, 41), (14, 17, 17), (35, 41, 36),
               (148, 120, 83), (83, 42, 24), (75, 70, 61), (174, 155, 123)]
    for i, (x, z, radius) in enumerate(placements(count)):
        angle = tau * rng.random()
        a, b = cos(angle)*radius, sin(angle)*radius
        matrix = f"{a} 0 {b} 0 0 {radius} 0 0 {-b} 0 {a} 0 {x} {GROUND} {z} 1"
        tint = rng.uniform(.8, 1.1)
        color = tuple(round(ch*tint) for ch in rng.choice(palette))
        index = rng.randrange(4)
        mesh = dict(source=f"stone{index}") if shared else dict(filePath=f"pebble{index}.ply", smoothAngle=65)
        yield node(f"river{i:05d}", "Instance" if shared else "Geometry", **mesh,
                   transform=matrix, color=color, shader=rng.choice(("flint", "chalk", "flint")))


def finishes():
    return "".join(node(name, "Shader", brdf="ggx", metallic=0, roughness=rough,
                        roughnessVariation=.14, roughnessScale=.22,
                        albedoVariation=.35, albedoScale=.37,
                        bumpStrength=.065, bumpScale=.06)
                   for name, rough in (("flint", .31), ("chalk", .66)))


def prototypes(prefix):
    return finishes() + "".join(node(f"stone{i}", "Geometry", prototype=1, transform=IDENTITY,
                                 filePath=f"{prefix}pebble{i}.ply", smoothAngle=65,
                                 shader="flint", color=(82, 71, 61)) for i in range(4))


def camera(x, y, z, drop, distance, lens):
    focus = hypot(drop, distance)
    a, d, k = distance / focus, drop / focus, sqrt(.5)
    matrix = f"{k} {-k*d} {k*a} 0 0 {a} {d} 0 {-k} {-k*d} {k*a} 0 {x} {y} {z} 1"
    return node("persp", "Camera", transform=matrix, thinLens=1, focusDistance=focus,
                lensSize=lens, horizontalAperture=1.2332671535, verticalAperture=1.8,
                focalLength=2.8, pixelRadius=1)


def fixture():
    # Oblique closeup of the same stones under one light, without Garden assets.
    return "".join((
        HEADER,
        node("time", "Clock", start=0, end=1, step=1, stableSamples=1),
        node("settings", "RenderSettings", resolution=(768, 432), pixelSamples=24,
             rayDepth=3, giMultiplier=1, numThreads=-1),
        camera(.81, .4, -4.16, 1.085, 1.71, .004),
        node("slate", "Shader", brdf="ggx", roughness=.54, metallic=0),
        node("floor", "Plane", planeType="Y", x=0, y=GROUND, z=0,
             pointA=(0, 0, 0), pointB=(1, 0, 0), pointC=(0, 0, 1),
             shader="slate", color=(33, 52, 54)),
        node("key", "PointLight", transform="1 0 0 0 0 1 0 0 0 0 1 0 2.1 .9 -2.7 1",
             intensity=4.5, color=(255, 238, 223), samples=1, castShadows="true", radius=0),
    ))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--count", type=int, default=1000)
    parser.add_argument("--fixture-only", action="store_true")
    args = parser.parse_args()
    if args.count < 1:
        parser.error("--count must be positive")
    OUT.mkdir(parents=True, exist_ok=True)
    vertices, faces = sphere()
    for index in range(4):
        pebble(index, vertices, faces)
    stones = "".join(instances(args.count))
    print(f"4 × {len(faces)} source triangles, {args.count:,} instances, "
          f"{args.count * len(faces):,} placed triangles")
    path = OUT / "pebbles.vx"
    path.write_text(fixture() + prototypes("") + stones)
    print(path)
    if args.fixture_only:
        return
    if not GARDEN.is_file():
        print("Garden skipped. Generate the painted Garden first with tools/garden_enamel.py.")
        return
    original = GARDEN.read_text()
    still = original.replace("    end = 180\n", "    end = 1\n", 1)
    if still == original or 'name = "ground"\ntype = "vxPlane"' not in original:
        raise ValueError("Expected the 180-frame Garden dolly")
    still = re.sub(r"^ +dolly(Start|End) = .*\n", "", still, flags=re.MULTILINE)
    path = GARDEN.with_name("garden_pebbles.vx")
    garden = still + prototypes("../instances/") + stones
    path.write_text(garden)
    print(path)
    path = GARDEN.with_name("garden_pebbles_detail.vx")
    detail = camera(.52, .37, -4.91, .88, 2.43, .010)
    path.write_text(re.sub(r'\nnode\n\{\nname = "persp"\ntype = "vxCamera"[^}]*\}\n',
                           detail, garden, count=1))
    print(path)


if __name__ == "__main__":
    main()
