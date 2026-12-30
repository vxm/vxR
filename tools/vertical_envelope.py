"""Sample the top of a triangle mesh along vertical lines in a Y-up scene."""
import numpy as np


def envelope(vertices, faces, x, z):
    """Return the highest Y at each (x[column], z[row]), NaN outside the mesh.

    Both windings count. Vertical faces have no projected area. Axes may run
    in either direction. Work in bounded batches even for large triangles.
    """
    vertices = np.asarray(vertices, dtype=np.float64)
    faces = np.asarray(faces, dtype=np.intp)
    x, z = np.asarray(x, dtype=np.float64), np.asarray(z, dtype=np.float64)
    height = np.full((len(z), len(x)), np.nan)
    if not len(faces) or not height.size:
        return height
    if x[0] > x[-1]:
        return envelope(vertices, faces, x[::-1], z)[:, ::-1]
    if z[0] > z[-1]:
        return envelope(vertices, faces, x, z[::-1])[::-1]

    def bounds(axis, column):
        values = vertices[faces, column]
        lo = axis.searchsorted(values.min(axis=1))
        hi = axis.searchsorted(values.max(axis=1), side="right")
        return lo, hi - lo

    # Enumerate only samples in projected bounding boxes, flattened in
    # triangle order. Empty boxes occupy no space in the prefix sum.
    x0, width = bounds(x, 0)
    z0, depth = bounds(z, 2)
    count = width * depth
    end = count.cumsum()
    batch = 1 << 18
    for start in range(0, end[-1], batch):
        sample = np.arange(start, min(start + batch, end[-1]))
        tri = end.searchsorted(sample, side="right")
        row, col = np.divmod(sample - (end[tri] - count[tri]), width[tri])
        col += x0[tri]
        row += z0[tri]
        px, pz = x[col], z[row]
        # Translate by the sample before evaluating the signed edge areas.
        # Shared edges then give opposite signs with the same rounding.
        def relative(k):
            u, y, v = vertices[faces[tri, k]].T
            return u - px, y, v - pz

        ax, ay, az = relative(0)
        bx, by, bz = relative(1)
        cx, cy, cz = relative(2)
        a, b, c = bx*cz - bz*cx, cx*az - cz*ax, ax*bz - az*bx
        area = a + b + c
        inside = ((a >= 0) & (b >= 0) & (c >= 0)) | ((a <= 0) & (b <= 0) & (c <= 0))
        hit = inside & (area != 0)
        y = (a*ay + b*by + c*cy)[hit] / area[hit]
        np.fmax.at(height, (row[hit], col[hit]), y)
    return height
