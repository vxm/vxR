"""Small weathered stones and sharp quartz fragments for the Sun Court sand."""
import numpy as np


def _hull(points):
    """Find outward supporting triangles of a small, non-coplanar point cloud."""
    faces = []
    # Group triples by first vertex to bound the temporary distance array.
    for i, p in enumerate(points[:-2]):
        j, k = np.triu_indices(len(points)-i-1, 1)
        j, k = j+i+1, k+i+1
        normals = np.cross(points[j]-p, points[k]-p)
        distance = normals @ (points-p).T
        forward = distance.max(axis=1) < 1e-12
        reverse = distance.min(axis=1) > -1e-12
        faces.extend((i, b, c) for b, c in zip(j[forward], k[forward]))
        faces.extend((i, c, b) for b, c in zip(j[reverse], k[reverse]))
    used, local = np.unique(faces, return_inverse=True)
    return points[used], local.reshape(-1, 3)


def prototypes():
    """Return six rounded rocks and four quartz chips as (xyz, faces, is_quartz).

    All meshes are centred on their bounding boxes and span one unit in X.
    Keep smooth shading on the rocks and leave the chip facets flat.
    """
    shapes = []
    for index, n in enumerate((78, 88, 76, 90, 82, 80, 13, 18, 11, 16)):
        rng = np.random.default_rng(6132 + index)
        quartz = index >= 6
        # Distribute sites over the sphere, then break the regular spacing.
        i = np.arange(n)
        y = (2*i+1)/n - 1
        azimuth = i*np.pi*(3-np.sqrt(5))
        r = np.sqrt(1-y*y)
        p = np.column_stack((r*np.cos(azimuth), y, r*np.sin(azimuth)))
        p += rng.normal(0, .14 if quartz else .046, p.shape)
        p /= np.linalg.norm(p, axis=1, keepdims=True)
        if quartz:
            # Unequal fracture lengths and an oblique break across one end.
            p *= rng.uniform(.66, 1.18, (n, 1))
            p[:, 1] += rng.uniform(-.5, .5)*p[:, 0]
            p[:, 2] *= 1 + rng.uniform(-.42, .42)*p[:, 0]
        else:
            # Weathered faces with a broad taper and worn, asymmetric lobes.
            p /= np.linalg.norm(p, ord=rng.uniform(2, 3.4), axis=1, keepdims=True)
            radius = 1 + .14*p[:, 0]
            for frequency, amplitude in ((2.5, .105), (5, .062), (8, .025)):
                wave = rng.uniform(-frequency, frequency, 3)
                radius += amplitude*np.sin(p @ wave + rng.uniform(0, 2*np.pi))
            p *= radius[:, None]
        p, faces = _hull(p)
        size = np.array([1, rng.uniform(.35, .7), rng.uniform(.6, .9)])
        p = ((p-p.min(axis=0))/np.ptp(p, axis=0) - .5)*size
        shapes.append((p, faces, quartz))
    return shapes
