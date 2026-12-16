"""Model the nine custom PLY parts in The Lunar Court. Uses only Python 3."""

import argparse
from math import cos, hypot, pi, sin
from pathlib import Path
from random import Random


class Mesh:
    def __init__(self):
        self.vertices = []
        self.faces = []

    def add(self, points, polygons=((0, 1, 2, 3),)):
        """Append a patch with local indices. The default patch is a quad."""
        start = len(self.vertices)
        self.vertices.extend(points)
        for loop in polygons:
            for b, c in zip(loop[1:], loop[2:]):
                self.faces.append((start + loop[0], start + b, start + c))

    def save(self, path):
        with path.open("w", encoding="ascii", newline="\n") as f:
            f.write("ply\nformat ascii 1.0\ncomment The Lunar Court - vxR\n")
            f.write(f"element vertex {len(self.vertices)}\n")
            f.write("property float x\nproperty float y\nproperty float z\n")
            f.write(f"element face {len(self.faces)}\n")
            f.write("property list uchar int vertex_indices\nend_header\n")
            f.writelines("%.10g %.10g %.10g\n" % p for p in self.vertices)
            f.writelines("3 %d %d %d\n" % tri for tri in self.faces)

    def turn(self, section, segments=240):
        """Revolve a closed (radius, depth) profile around local Z."""
        count = len(section)
        points, faces = [], []
        for i in range(segments):
            angle = 2 * pi * i / segments
            points.extend((r * cos(angle), r * sin(angle), z) for r, z in section)
            a = i * count
            b = (i + 1) % segments * count
            for j in range(count):
                k = (j + 1) % count
                faces.append((a + j, b + j, b + k, a + k))
        self.add(points, faces)

    def wire(self, radius, z, thickness, segments=288):
        angles = (2 * pi * j / 12 for j in range(12))
        self.turn([(radius + thickness * cos(a), z + thickness * sin(a))
                   for a in angles], segments)


def radial(angle, radius, side, z):
    return (radius * cos(angle) - side * sin(angle),
            radius * sin(angle) + side * cos(angle), z)


def dial(mesh):
    mesh.wire(1.536, .005, .023)
    mesh.wire(1.421, -.004, .014)
    mesh.wire(1.32, -.042, .018)
    # Three lengths of raised index connect the outer wire to the chapter ring.
    for i in range(120):
        angle = 2 * pi * i / 120
        if i % 10 == 0:
            inner, width = 1.336, .016
        elif i % 5 == 0:
            inner, width = 1.37, .009
        else:
            inner, width = 1.44, .0042
        mesh.add([radial(angle, r, side, z)
                  for z in (-.037, .010) for r in (inner, 1.525) for side in (-width, width)],
                 [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
                  (2, 3, 7, 6), (1, 5, 7, 3), (0, 2, 6, 4)])


def enamel(mesh):
    mesh.turn([(1.296, -.018), (1.304, -.026), (1.419, -.026), (1.426, -.019),
               (1.426, .032), (1.418, .040), (1.304, .040), (1.296, .032)])


def lune(mesh):
    mesh.turn([(.0001, -.003), (1.298, -.003), (1.32, .003),
               (1.32, .023), (.0001, .023)], 200)


def gilt(mesh):
    mesh.wire(1.26, -.009, .008)
    mesh.wire(1.233, -.009, .0035)
    for j in range(72):
        angle = 2 * pi * j / 72
        height = .173 if j % 6 == 0 else .104 if j % 3 == 0 else .055
        width = .026 if j % 6 == 0 else .014
        r = 1.228
        outline = [(r, 0), (r - height * .29, -width), (r - height, 0),
                   (r - height * .29, width)]
        mesh.add([radial(angle, dist, side, -.008) for dist, side in outline])


def zodiac(mesh):
    # Place the six large stars first, then scatter smaller ones between them.
    rng = Random(654)
    stars = [(-.79, .44, .094), (-.42, .867, .064), (-.572, .259, .062),
             (.82, .38, .061), (-.957, .091, .055), (.218, .937, .036)]
    for _ in range(120):
        x, y = rng.uniform(-1.10, 1.10), rng.uniform(-.52, 1.075)
        if .16 < x*x + y*y < 1.12 and all(
                hypot(sx - x, sy - y) > r + .047 for sx, sy, r in stars):
            stars.append((x, y, rng.uniform(.009, .028)))
    for x, y, radius in stars:
        points = [(x, y, -.009 - radius * .22)]
        for j in range(8):
            angle = -j * pi / 4
            r = radius if j % 2 == 0 else radius * .28
            points.append((x + r * cos(angle), y + r * sin(angle), -.008))
        mesh.add(points, [(0, j + 1, (j + 1) % 8 + 1) for j in range(8)])


def guilloche(mesh):
    for level, width in [(-.103, .009), (.103, .009), (-.085, .003), (.085, .003)]:
        mesh.wire(1.119, level, width, 256)
    for j in range(96):
        angle = pi * j / 48
        outline = [(-.021, 0), (0, .078), (.021, 0), (0, -.078)]
        points = [(1.129 * cos(angle), 1.129 * sin(angle), 0)]
        points.extend(radial(angle, 1.113, dx, dz) for dx, dz in outline)
        mesh.add(points, [(0, (i + 1) % 4 + 1, i + 1) for i in range(4)])


def orbit(mesh):
    for r in (1.316, 1.353, 2.377, 2.402, 2.994, 3.004, 3.095):
        mesh.wire(r, 0, .003 if r in (1.316, 2.402, 3.004) else .008)


def fretwork(mesh):
    # The two screens voxelize this flat pattern. The grid provides thickness.
    for k in range(-3, 4):
        x = k * .42
        mesh.add([(x - .025, 0, 0), (x + .025, 0, 0), (x + .025, 5, 0), (x - .025, 5, 0)])
    for j in range(7):
        for k in range(-3, 3):
            for side in (-1, 1):
                x, y = k * .42 + .21, j * .84
                end = x + .21 * side
                mesh.add([(x, y + .06, 0), (end, y + .41, 0),
                          (end, y + .47, 0), (x, y + .12, 0)])
                mesh.add([(end, y + .41, 0), (x, y + .755, 0),
                          (x, y + .815, 0), (end, y + .47, 0)])


def jewel(mesh):
    # Fit a rounded triangular nose to the rabbit's face in the casting frame.
    rings = [(.01, -.018), (.34, -.017), (.65, -.014), (.88, -.009),
             (1, -.001), (.99, .007), (.7, .03), (.015, .036)]
    points, faces = [], []
    n = 48
    for j, (r, h) in enumerate(rings):
        for i in range(n):
            angle = 2 * pi * i / n
            radius = r * (1 + .135 * r * sin(3 * angle))
            dx, dy = .042 * radius * cos(angle), .031 * radius * sin(angle)
            points.append((.441 + .939 * dx - .063 * dy - .338 * h,
                           1.054 + .983 * dy - .183 * h,
                           -.832 + .343 * dx + .172 * dy + .923 * h))
            if j:
                p = (j - 1) * n + i
                q = (j - 1) * n + (i + 1) % n
                faces.append((p, q, q + n, p + n))
    faces.extend([range(n - 1, -1, -1), range(len(points) - n, len(points))])
    mesh.add(points, faces)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="Directory to write the nine PLY files")
    output = parser.parse_args().output
    output.mkdir(parents=True, exist_ok=True)
    for part in (dial, enamel, lune, gilt, zodiac, guilloche, orbit, fretwork, jewel):
        mesh = Mesh()
        part(mesh)
        mesh.save(output / (part.__name__ + ".ply"))
