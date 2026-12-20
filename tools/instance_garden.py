"""Scatter river pebbles for a Garden still and a small, portable vxInstance test.

Run python3 tools/instance_garden.py [--count 1000]. The standalone scene
only needs its four generated PLY files. If the painted Garden has already
been generated, the same stones also appear in a copy of its opening pose.
Use --clusters for the 6,000-stone Garden with three lamps and one voxel
tiger in place of the three front-left tiles.
Use --stress for 30,000 stones and the larger 84³ tiger in separate files.
"""
import argparse
from collections import defaultdict
from io import StringIO
from math import cos, floor, hypot, radians, sin, sqrt, tau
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


# Scale, yaw, X, Z, pigment and the measured XZ bounds of the rotated scan.
# The scan's lowest vertex is at Y=0. Keep each base between the brass wires.
LAMPS = (
    (.84375, 115, -.92, -2.62, (85, 10, 4), (-1.359, -.488, -2.855, -2.347)),
    (.485, -116, .54, -1.90, (32, 75, 55), (.341, .764, -2.083, -1.700)),
    (.345, 66, -.575, -1.62, (142, 60, 14), (-.735, -.430, -1.759, -1.493)),
)


def lamp_group(scene):
    prototype = node("lamp_scan", "Geometry", prototype=1, filePath="../../scenes/garden/oil_lamp.ply",
                     smoothAngle=48, shader="lapis")
    copies = []
    for i, (scale, yaw, x, z, pigment, _) in enumerate(LAMPS):
        c, s = scale*cos(radians(yaw)), scale*sin(radians(yaw))
        transform = f"{c} 0 {-s} 0 0 {scale} 0 0 {s} 0 {c} 0 {x} {GROUND} {z} 1"
        copies.append(node(f"oil_lamp{i}", "Instance", source="lamp_scan", transform=transform,
                           color=pigment))
    scene, changed = re.subn(r'\nnode\n\{\nname = "oil_lamp"\ntype = "vxGeometry"[^}]*\}\n',
                             prototype + "".join(copies), scene)
    if changed != 1:
        raise ValueError("Expected one Garden oil lamp")
    return scene


def clear_front_left(scene):
    """Remove the near row of three tiles together with their fractal generators."""
    tiles = {"tile201", "tile211", "tile221"}
    found = set()

    def keep_node(match):
        block = match.group()
        for field, name in re.findall(r'^\s*(name|grid) = "([^"]+)"', block, re.MULTILINE):
            if name in tiles:
                if field == "name":
                    found.add(name)
                return ""
        return block

    result = re.sub(r'\nnode\n\{[^}]*\}\n', keep_node, scene)
    if found != tiles:
        raise ValueError("Expected three front-left tiles in the painted Garden")
    return result


def tiger_grid(larger=False):
    """Preserve the scan's overhangs by voxelizing only its surface."""
    factor, cells = (1.16, 84) if larger else (1, 54)
    size = 1.24 * factor
    x, z = (2.07, -2.91) if larger else (2.037, -2.895)
    y = GROUND + size/2
    grid = node("tiger_blocks", "Grid", transform=f"1 0 0 0 0 1 0 0 0 0 1 0 {x} {y} {z} 1",
                size=size, resolution=cells, fill="mesh", color=(43, 67, 62), shader="stoneware",
                bevelRadius=.165*size/cells, studs=0, grounded=1)
    # Fit the rotated scan's XZ bounds to the grid center. The minimum Y
    # of the source is -.014496. Place it just inside the lowest voxel layer.
    scale, yaw = .469*factor, radians(-62)
    c, s = scale*cos(yaw), scale*sin(yaw)
    tx, ty, tz = x - .0431643953999886*factor, GROUND + .002 + scale*.014496, z + .015985846931712*factor
    matrix = f"{c} 0 {-s} 0 0 {scale} 0 0 {s} 0 {c} 0 {tx} {ty} {tz} 1"
    return grid + node("tiger_scan", "GridGeometry", grid="tiger_blocks",
                       filePath="../../geometry/tiger_snake.ply", transform=matrix)


# Overlapping pockets with different widths and skews. X increases to camera left.
# Each entry gives weight, X, Z, width, depth and horizontal drift with depth.
POCKETS = (
    (16, .52, -3.19, .137, .105, -.68),
    (7, .41, -2.95, .071, .110, .36),
    (12, .68, -2.60, .157, .118, .87),
    (10, 1.23, -2.50, .083, .158, -.28),
    (8, .94, -2.18, .123, .085, -.95),
    (5, 1.27, -1.76, .136, .114, .44),
    (7, .27, -1.67, .142, .068, 1.18),
    (11, -1.17, -2.95, .142, .101, -.86),
    (9, -.79, -3.15, .146, .079, -1.16),
    (4, -.48, -3.26, .071, .05, .56),
    (8, -.52, -2.09, .124, .069, .81),
    (3, -.70, -1.77, .052, .109, .40),
)
KEEP_CLEAR = (
    (.79, 1.27, -3.22, -2.73),     # copper bird
    (-.39, .23, -3.40, -2.47),    # dogs and the foreground directly below them
    *(lamp[-1] for lamp in LAMPS),
)


def open_floor(x, z, radius):
    if abs(x) + radius >= 1.408 or z - radius < -3.36 or z + radius > -1.425:
        return False
    if hypot(x + 1.30, z + 1.66) < .49 + radius:
        return False
    return not any(left-radius < x < right+radius and front-radius < z < back+radius
                   for left, right, front, back in KEEP_CLEAR)


def placements(count, clusters=False):
    """Pack the large stones first and fill the gaps with smaller grains."""
    rng = Random(271828)
    scale = min(1.0, sqrt(6000 / count)) if clusters else min(1.65, sqrt(1000 / count))
    cell = .054 * scale
    occupied = defaultdict(list)
    weights = [p[0] for p in POCKETS]
    # Keep clear of the brass floor wires, voxel blocks and sculptures.
    rings = (2.377, 2.402, 2.994, 3.004, 3.095)
    for i in range(count):
        t = 1 - i/count
        radius = scale * (.0034 + .008*t**5 + .042*t**56 if clusters else .005 + .046*t**8)
        for _ in range(2000):
            if clusters:
                _, cx, cz, width, depth, skew = rng.choices(POCKETS, weights)[0]
                z = rng.gauss(cz, depth)
                x = rng.gauss(cx + skew*(z - cz), width)
                if not open_floor(x, z, radius):
                    continue
            else:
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


def stress_placements(count):
    """Retain the original scatter, then add fine grains and a drift by the tiger."""
    rng = Random(314159)
    # Index every cell touched by a footprint. This keeps a small search area
    # for new grains even when the largest original stones are 35 times wider.
    occupied = defaultdict(list)

    def cells(x, r):
        return range(floor((x-r)/.014), floor((x+r)/.014)+1)

    def place(x, z, r):
        keys = [(i, j) for i in cells(x, r) for j in cells(z, r)]
        if any((x-a)**2+(z-b)**2 < (r+s)**2 for k in keys for a, b, s in occupied.get(k, ())):
            return False
        for key in keys:
            occupied[key].append((x, z, r))
        return True

    for x, z, r in placements(6000, True):
        if not place(x, z, r):
            raise ValueError("Original pebble footprints overlap")
        yield x, z, r

    extra = count - 6000
    scale = min(1., sqrt(24000 / extra)) if extra else 1.
    weights = [p[0] for p in POCKETS]
    for i in range(extra):
        t = 1 - i/extra
        left = i % 5 == 0
        r = scale * (.0017 + .0018*t**5 + .019*t**60 if left else .00145 + .00085*t**4 + .0075*t**80)
        for _ in range(2000):
            if left:
                z = rng.gauss(-2.83, .187)
                x = rng.gauss(2.902 + .098*sin(9*z), .095)
                if not (2.70 + r < x < 3.215 - r and -3.28 + r < z < -2.4 - r):
                    continue
            else:
                _, cx, cz, width, depth, skew = rng.choices(POCKETS, weights)[0]
                z = rng.gauss(cz, depth)
                x = rng.gauss(cx + skew*(z - cz), width)
                if not open_floor(x, z, r):
                    continue
                if any(abs(hypot(x+.265, z)-wire) < .010+r for wire in (2.377, 2.402, 2.994, 3.004, 3.095)):
                    continue
            if place(x, z, r):
                yield x, z, r
                break
        else:
            raise RuntimeError(f"Could not fit extra pebble {i} of {extra}")


def instances(count, shared=True, clusters=False, stress=False):
    rng = Random(985)
    palette = [(34, 33, 30), (61, 52, 41), (14, 17, 17), (35, 41, 36),
               (148, 120, 83), (83, 42, 24), (75, 70, 61), (174, 155, 123)]
    if clusters or stress:
        palette = [(18, 18, 16), (42, 32, 21), (12, 15, 15), (25, 32, 28),
                   (57, 41, 28), (73, 29, 13), (50, 47, 41), (23, 20, 19)]
    positions = stress_placements(count) if stress else placements(count, clusters)
    for i, (x, z, radius) in enumerate(positions):
        angle = tau * rng.random()
        a, b = cos(angle)*radius, sin(angle)*radius
        matrix = f"{a} 0 {b} 0 0 {radius} 0 0 {-b} 0 {a} 0 {x} {GROUND} {z} 1"
        tint = rng.uniform(.8, 1.1)
        accent = i < 6000 if stress else clusters
        pigment = (148, 120, 83) if accent and rng.random() < .023 else rng.choice(palette)
        color = tuple(round(ch*tint) for ch in pigment)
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
    study = parser.add_mutually_exclusive_group()
    study.add_argument("--clusters", action="store_true",
                       help="Scatter darker pebbles in patches and arrange three Garden lamps")
    study.add_argument("--stress", action="store_true",
                       help="Keep the clustered stones and add gravel around a larger voxel tiger")
    parser.add_argument("--count", type=int, help="Default 1000, 6000 with --clusters, 30000 with --stress")
    parser.add_argument("--fixture-only", action="store_true")
    args = parser.parse_args()
    if args.count is None:
        args.count = 30000 if args.stress else 6000 if args.clusters else 1000
    if args.stress and args.count < 6000:
        parser.error("--stress retains the initial 6000 stones")
    if args.count < 1:
        parser.error("--count must be positive")
    OUT.mkdir(parents=True, exist_ok=True)
    vertices, faces = sphere()
    for index in range(4):
        pebble(index, vertices, faces)
    stones = "".join(instances(args.count, clusters=args.clusters, stress=args.stress))
    print(f"4 × {len(faces)} source triangles, {args.count:,} instances, "
          f"{args.count * len(faces):,} placed triangles")
    name = "pebbles_stress" if args.stress else "pebbles_clusters" if args.clusters else "pebbles"
    path = OUT / f"{name}.vx"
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
    if args.clusters or args.stress:
        still = lamp_group(clear_front_left(still))
    path = GARDEN.with_name(f"garden_{name}.vx")
    garden = still + prototypes("../instances/") + stones
    if args.clusters:
        comparison = GARDEN.with_name(f"garden_{name}_open.vx")
        comparison.write_text(garden)
        print(comparison)
    if args.clusters or args.stress:
        garden += tiger_grid(args.stress)
    path.write_text(garden)
    print(path)
    path = GARDEN.with_name(f"garden_{name}_detail.vx")
    detail = camera(.52, .37, -4.91, .88, 2.43, .010)
    path.write_text(re.sub(r'\nnode\n\{\nname = "persp"\ntype = "vxCamera"[^}]*\}\n',
                           detail, garden, count=1))
    print(path)


if __name__ == "__main__":
    main()
