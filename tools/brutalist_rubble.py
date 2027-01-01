"""Cast concrete fragments for Sun Court. Metres, Y up, front at negative Z."""
from pathlib import Path

import numpy as np


# Footprints follow the surviving cast edge from left to right, then the
# fracture back to its start. The coordinates here are millimetres.
_SHAPES = (
    ("tie", (.83, .18, .50), 35,
     [(0, 0), (242, 0), (362, 0), (669, 0), (723, 22), (704, 61), (830, 117),
      (777, 169), (783, 208), (653, 242), (602, 325), (398, 390), (352, 374),
      (332, 420), (185, 500), (155, 451), (63, 422), (21, 336), (0, 323)]),
    ("slab", (.56, .13, .29), 16,
     [(0, 0), (508, 0), (560, 61), (503, 144), (467, 147), (458, 198),
      (320, 162), (283, 182), (264, 159), (151, 225), (120, 290), (36, 274),
      (54, 191), (0, 114)]),
    ("spall", (.29, .08, .21), 9,
     [(0, 58), (65, 31), (166, 0), (290, 34), (240, 61), (226, 94),
      (181, 90), (144, 168), (49, 210), (22, 165), (36, 122)]),
    ("chip", (.11, .043, .075), 4,
     [(0, 50), (30, 0), (69, 12), (92, 9), (110, 30), (104, 45),
      (64, 75), (40, 55), (23, 63)]),
)


def _cap(p):
    """Clip convex ears from a concave XZ contour, preferring broad triangles."""
    indices = np.arange(len(p))
    while len(indices) > 3:
        a = p[indices]
        e = np.roll(a, -1, axis=0)-a
        d = a[None, :, :]-a[:, None, :]
        side = e[:, 0, None]*d[:, :, 1] - e[:, 1, None]*d[:, :, 0]
        after = np.roll(side, -1, axis=0)
        # The third edge (i+2 -> i) closes the proposed ear.
        back = -e-np.roll(e, -1, axis=0)
        area = e[:, 1]*back[:, 0]-e[:, 0]*back[:, 1]
        covered = ((side >= -1e-14) & (after >= -1e-14)
                   & (back[:, 0, None]*d[:, :, 1]-back[:, 1, None]*d[:, :, 0] >= -1e-14))
        ok = (area > 1e-14) & (covered.sum(axis=1) == 3)
        if not ok.any():
            raise ValueError("Broken slab has a crossed or degenerate contour")
        i = np.argmax(np.where(ok, area/np.sum(back*back, axis=1), -1))
        yield tuple(indices[(i+np.arange(3)) % len(indices)])
        indices = np.delete(indices, (i+1) % len(indices))
    yield tuple(indices)


def _rings(rng, name, size, pitch, outline):
    """Uneven breaks and worn arrises along the original planes of the pour."""
    outline = np.array(outline)*.001
    pitch *= .001
    contour, cast, bore = [], [], []
    for i, (a, b) in enumerate(zip(outline, np.roll(outline, -1, axis=0))):
        if name == "tie" and i == 1:
            # A fracture through a form tie exposes half the tapered socket.
            bore = np.arange(len(contour)+1, len(contour)+14)
            contour.append(a)
            angle = np.linspace(np.pi, 0, len(bore))
            contour.extend([.302, 0]+.015*np.column_stack((np.cos(angle), np.sin(angle))))
            continue
        n = max(1, round(np.linalg.norm(b-a)/pitch))
        t = np.arange(n, dtype=float)
        t[1:] += rng.uniform(-.18, .18, n-1)
        if a[1] == b[1] == 0:
            cast.extend(range(len(contour), len(contour)+n))
        contour.extend(a + (t/n)[:, None]*(b-a))

    p = np.array(contour)
    tangent = np.roll(p, -1, axis=0)-np.roll(p, 1, axis=0)
    inward = np.column_stack((-tangent[:, 1], tangent[:, 0]))
    inward /= np.linalg.norm(inward, axis=1)[:, None]
    drift = rng.uniform(-.48, .48, len(p))
    drift[cast] = 0
    # Clusters of spalled material along the upper and lower edges.
    chips = np.maximum(0, rng.normal(.05, .38, (2, len(p))))
    chips += .4*(np.roll(chips, 1, axis=1)+np.roll(chips, -1, axis=1))
    for level, radius in ((0, .023), (.12, .012), (.37, .011),
                          (.63, .011), (.82, .012), (.95, .024), (1, .029)):
        loss = rng.uniform(-.29, .29, len(p))
        loss[cast] *= .055
        loss += drift*(level-.5)
        if level in (0, 1):
            loss = .46*loss + np.minimum(.4, chips[int(level)]) + .08
        q = p + pitch*loss[:, None]*inward
        y = np.full(len(p), float(level))
        if level not in (0, 1):
            y += rng.uniform(-1, 1, len(p))*min(.073, level*.44, (1-level)*.44)
        if name == "tie":
            q[bore] = [.302, 0] + (p[bore]-[.302, 0])*(radius/.015)
            y[bore] = level
        yield np.column_stack((q[:, 0], size[1]*y, q[:, 1]))


def _aggregate(rng, vertices, triangle, radius, depth):
    """Replace a facet with embedded gravel or the socket left by a lost grain."""
    p = np.array([vertices[i] for i in triangle])
    edge = np.roll(p, -1, axis=0)-p
    length = np.linalg.norm(edge, axis=1)
    normal = np.cross(edge[0], edge[1])
    area2 = np.linalg.norm(normal)
    normal /= area2
    center = np.sum(p*np.roll(length, -1)[:, None], axis=0)/length.sum()
    r = min(radius, .79*area2/length.sum())
    rays = p-center
    rays /= np.linalg.norm(rays, axis=1)[:, None]
    between = rays + np.roll(rays, -1, axis=0)
    between /= np.linalg.norm(between, axis=1)[:, None]
    axes = np.stack((rays, between), axis=1).reshape(6, 3)
    start = len(vertices)
    for size, height in ((1, -.055), (.61, .83*depth)):
        ring = size*axes*rng.uniform(.82, 1, (6, 1))
        vertices.extend(center + r*(ring + height*normal))
    vertices.append(center + (r*depth)*normal)
    for i, a in enumerate(triangle):
        b, k = triangle[(i+1) % 3], start+2*i
        yield a, b, k+1
        yield b, start+(2*i+2) % 6, k+1
        yield a, k+1, k
    for i in range(6):
        a, b = start+i, start+(i+1) % 6
        yield a, b, b+6
        yield a, b+6, a+6
        yield a+6, b+6, start+12


def _fragment(name, size, pitch, outline):
    rng = np.random.default_rng(70427+pitch)
    rings = list(_rings(rng, name, size, pitch, outline))
    n = len(rings[0])
    vertices = list(np.concatenate(rings))
    top = len(vertices)-n
    faces = list(_cap(rings[0][:, [0, 2]]))
    faces.extend(tuple(top+i for i in tri[::-1]) for tri in _cap(rings[-1][:, [0, 2]]))
    for row in range(0, top, n):
        for i in range(n):
            a, b = row+i, row+(i+1) % n
            pair = ((a, a+n, b+n), (a, b+n, b))
            if rng.random() < .5:
                pair = ((a, a+n, b), (b, a+n, b+n))
            for tri in pair:
                # Keep the cast plane and machined half-bore intact.
                if vertices[a][2] > .08*size[2] and rng.random() < .06:
                    depth = rng.choice((-.38, .46, .56))
                    faces.extend(_aggregate(rng, vertices, tri, rng.uniform(.004, .011), depth))
                else:
                    faces.append(tri)
    xyz = np.array(vertices)
    xyz = ((xyz-xyz.min(axis=0))/np.ptp(xyz, axis=0) - [.5, 0, .5])*size
    return xyz, np.array(faces, dtype=np.int32)


def _write(path, xyz, faces):
    # Use the same metres per tile as the architecture. Split PLY corners at
    # UV seams only. Identical coordinates weld in TriangleMesh::positionGroups.
    a, b, c = xyz[faces].transpose(1, 0, 2)
    axis = np.argmax(abs(np.cross(b-a, c-a)), axis=1)
    keys = faces + len(xyz)*axis[:, None]
    used, ids = np.unique(keys, return_inverse=True)
    points = xyz[used % len(xyz)]
    axes = np.array([[2, 1], [0, 2], [0, 1]])[used // len(xyz)]
    uv = (np.take_along_axis(points, axes, axis=1)+[1.56, .62])/[9.6, 4.8]
    with path.open("w", encoding="ascii") as f:
        f.write(f"ply\nformat ascii 1.0\nelement vertex {len(points)}\n")
        f.write("property double x\nproperty double y\nproperty double z\nproperty double u\nproperty double v\n")
        f.write(f"element face {len(faces)}\nproperty list uchar uint vertex_indices\nend_header\n")
        np.savetxt(f, np.column_stack((points, uv)), fmt="%.17g")
        np.savetxt(f, ids.reshape(-1, 3), fmt="3 %d %d %d")


def write_prototypes(destination_dir):
    """Write four cement meshes. Return (filename, welded XYZ, triangle indices).

    The X/Z bounding box is centred at the origin. Lowest Y is zero.
    """
    directory = Path(destination_dir)
    directory.mkdir(parents=True, exist_ok=True)
    result = []
    for shape in _SHAPES:
        filename = f"rubble-{shape[0]}.ply"
        points, faces = _fragment(*shape)
        _write(directory / filename, points, faces)
        result.append((filename, points, faces))
    return result
