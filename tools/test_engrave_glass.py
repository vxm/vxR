"""Checks for layered laser sampling. Run from the checkout root with NumPy."""
from itertools import product
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace

import numpy as np

import engrave_glass as glass


def check_spacing(sites, pitch):
    # Independent 3-D check on the actual serialized and posed sites.
    buckets = {}
    offsets = list(product((-1, 0, 1), repeat=3))
    scaled = sites / pitch
    for point, (x, y, z) in zip(scaled.tolist(), np.floor(scaled).astype(int).tolist()):
        for i, j, k in offsets:
            for other in buckets.get((x+i, y+j, z+k), ()):
                assert sum((a-b)**2 for a, b in zip(point, other)) >= 1 - 1e-10
        buckets.setdefault((x, y, z), []).append(point)


# Changing the diagonal of a triangle pair cannot change the sampled plane.
vertices = np.array([[0., 0., .5], [1., 0., .5], [1., 1., .5], [0., 1., .5]])
left = vertices[[[0, 1, 2], [0, 2, 3]]]
right = vertices[[[0, 1, 3], [1, 2, 3]]]
sample = lambda t: glass.project(t, 2, .05, np.random.default_rng(33))
front, rear = sample(np.concatenate((left, right + [0, 0, 1])))
assert len(front) == 400
np.testing.assert_array_equal(front, sample(right)[0])
np.testing.assert_array_equal(rear, front + [0, 0, 1])

with TemporaryDirectory() as folder:
    path = Path(folder) / "test.vx"
    options = SimpleNamespace(out=path, pitch=.006, tilt=12, yaw=-2)
    glass.portrait(options)
    files = (path.with_name("test-bunny.ply"), path.with_name("test-floor.ply"))
    bunny, floor = [np.loadtxt(p, skiprows=9) for p in files]
    all_sites = np.vstack((bunny, floor))
    assert len(bunny) > 1000 and len(floor) > 100
    assert np.linalg.norm(all_sites, axis=1).max() + .5 * options.pitch < glass.HOST_RADIUS
    check_spacing(all_sites, options.pitch)
    # All dots under the paws are coplanar, even after the rigid pose.
    assert np.linalg.svd(floor - floor.mean(0), compute_uv=False)[-1] < 1e-11
    saved = [p.read_bytes() for p in files]
    glass.portrait(options)
    assert saved == [p.read_bytes() for p in files]
    print("Passed projection, spacing, containment, coplanarity and repeatability checks")

    options.face_pair = True
    glass.portrait(options)
    control, detailed = (np.loadtxt(path.with_name("test-" + s + ".ply"), skiprows=9)
                         for s in ("control", "selective"))
    assert sorted(control.tolist()) == sorted(bunny.tolist())
    check_spacing(np.vstack((detailed, floor)), options.pitch)
    tris, sites, _, rotation = glass.plan(options.pitch, options.tilt, options.yaw)
    _, cut = glass.face_masks(sites)
    common = len(sites) - int(cut.sum())
    assert 0 < common < len(sites) and len(detailed) > common
    np.testing.assert_array_equal(control[:common], detailed[:common])
    weights, removed = glass.face_masks(detailed[common:] @ rotation.T)
    assert not removed.any() and (weights > 0).all()
    # The outdoor Garden has two additional passes beneath the surface.
    baseline, garden = glass.face_pair(sites, tris, options.pitch, passes=3)
    np.testing.assert_array_equal(baseline[:common], garden[:common])
    np.testing.assert_array_equal(baseline @ rotation, control)
    assert len(garden) > len(detailed)
    weights, removed = glass.face_masks(garden[common:])
    assert not removed.any() and (weights > 0).all()
    check_spacing(np.vstack((garden @ rotation, floor)), options.pitch)
    print("Face pair passed shared site IDs, local changes and three-dimensional clearance")
