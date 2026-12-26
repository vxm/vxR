"""Retriangulate three concave caps on the shipped Stanford bunny for emission."""
from argparse import ArgumentParser
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "scenes/lunar_court/rabbit_closed.ply"
DESTINATION = ROOT / "images/incandescent/rabbit-emitter.ply"


def triangulate(ring, points, existing):
    # These three rims are simple polygons seen from below. In XZ projection
    # a positive signed area corresponds to an outward (negative Y) normal.
    # Split each subchain at its best third vertex. Requiring positive area
    # throughout prevents folded fans. Minimise total squared 3D edge length
    # to favour short local diagonals along the narrow openings.
    n = len(ring)
    cost = {(i, i + 1): 0.0 for i in range(n - 1)}
    split = {}
    for length in range(2, n):
        for i in range(n - length):
            j = i + length
            a, c = ring[i], ring[j]
            if length < n - 1 and ((a, c) in existing or (c, a) in existing):
                continue
            ax, _, az = points[a]
            cx, _, cz = points[c]
            for k in range(i + 1, j):
                if (i, k) not in cost or (k, j) not in cost:
                    continue
                bx, _, bz = points[ring[k]]
                if (bx - ax) * (cz - az) <= (cx - ax) * (bz - az):
                    continue
                weight = cost[i, k] + cost[k, j]
                if (i, j) not in cost or weight < cost[i, j]:
                    cost[i, j] = weight
                    split[i, j] = k
            if (i, j) in cost:
                cost[i, j] += sum((u - v)**2 for u, v in zip(points[a], points[c]))

    def triangles(i, j):
        if j == i + 1:
            return
        k = split[i, j]
        yield ring[i], ring[k], ring[j]
        yield from triangles(i, k)
        yield from triangles(k, j)

    if (0, n - 1) not in split:
        raise ValueError("Could not triangulate bunny rim")
    yield from triangles(0, n - 1)


def repair(source: Path, destination: Path):
    """Write a separate PLY, preserving all scan vertices and original scan faces."""
    if source.resolve() == destination.resolve() or (destination.exists() and source.samefile(destination)):
        raise ValueError("Choose a separate destination for the repaired mesh")
    header, body = source.read_text(encoding="ascii").split("end_header\n")
    if "element vertex 35952\n" not in header or "element face 69674\n" not in header:
        raise ValueError("Expected the shipped Stanford bunny with capped boundary loops")
    lines = body.splitlines(keepends=True)
    vertices, faces = lines[:35952], lines[35952:]
    points = [tuple(map(float, row.split())) for row in vertices]
    fans = {35948: [], 35949: [], 35950: []}
    output_faces, existing = [], set()
    for line in faces:
        size, a, b, c = map(int, line.split())
        if size != 3:
            raise ValueError("Expected triangles")
        if c in fans:
            fans[c].append((a, b))
        else:
            output_faces.append(line)
            existing.update(((a, b), (b, c), (c, a)))
    if len(faces) != 69674 or [len(f) for f in fans.values()] != [22, 42, 80]:
        raise ValueError("Unexpected bunny caps")
    for fan in fans.values():
        ring = [a for a, _ in reversed(fan)]
        if list(zip(ring, ring[1:] + ring[:1])) != fan[::-1]:
            raise ValueError("Broken bunny rim")
        for a, b, c in triangulate(ring, points, existing):
            output_faces.append(f"3 {a} {b} {c}\n")
            existing.update(((a, b), (b, c), (c, a)))
    if len(existing) != len(output_faces) * 3 or any((b, a) not in existing for a, b in existing):
        raise ValueError("Repaired mesh must have paired, oppositely wound edges")
    header = header.replace("element face 69674", f"element face {len(output_faces)}")
    data = (header + "end_header\n" + "".join(vertices + output_faces)).encode("ascii")
    # Regenerating a scene with the same geometry can reuse the existing BVH.
    if destination.is_file() and destination.read_bytes() == data:
        return
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(data)


if __name__ == "__main__":
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("source", nargs="?", type=Path, default=SOURCE)
    parser.add_argument("destination", nargs="?", type=Path, default=DESTINATION)
    args = parser.parse_args()
    repair(args.source, args.destination)
    print(args.destination)
