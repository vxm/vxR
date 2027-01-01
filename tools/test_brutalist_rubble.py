"""Geometry and texture checks for Sun Court's fractured concrete."""
from pathlib import Path
import re
from tempfile import TemporaryDirectory
import unittest

import numpy as np

from brutalist_rubble import write_prototypes
from brutalist_grit import floor_patch
from brutalist_scree import BLOCKS, fragments, grain_view
from instance_garden import node


class RubbleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.directory = Path(folder.name)
        cls.fragments = write_prototypes(cls.directory)

    def test_solids(self):
        self.assertEqual(len(self.fragments), 4)
        for name, xyz, faces in self.fragments:
            with self.subTest(name):
                self.assertEqual(xyz[:, 1].min(), 0)
                np.testing.assert_allclose((xyz.max(0)+xyz.min(0))[[0, 2]], 0, atol=1e-14)
                a, b, c = xyz[faces].transpose(1, 0, 2)
                normals = np.cross(b-a, c-a)
                self.assertTrue((np.linalg.norm(normals, axis=1) > 0).all())
                self.assertGreater(np.sum(a*normals), 0)
                edges = {(i, j) for tri in faces for i, j in zip(tri, np.roll(tri, 1))}
                self.assertEqual(len(edges), 3*len(faces))
                self.assertTrue(all((j, i) in edges for i, j in edges))
                self.assertEqual(len(xyz) - len(edges)//2 + len(faces), 2)

    def test_grain_view(self):
        lens = node("persp", "Camera", lensModel="probe", focusDistance=.242, sensorGain=3926.26,
                    transform="1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1")
        grain = node("grain684", "Instance", shader="milkyQuartz",
                     transform=".003 0 0 0 0 .003 0 0 0 0 .003 0 1 2 3 1")
        scene = node("persp", "Camera", lensModel="spherical") + grain
        result = grain_view(scene, lens)
        self.assertTrue(result.endswith(grain))
        self.assertIn("sensorGain = 3926.26", result)
        pose = re.search(r'transform = \[(.*?)\]', result)[1]
        tr = np.fromstring(pose, sep=" ").reshape(4, 4)
        axis = (tr[0,:3]+tr[2,:3])/np.sqrt(2)
        np.testing.assert_allclose(tr[3,:3]+.242*axis, [1., 2.+.22*.003, 3.], atol=1e-14, rtol=0)
        for invalid in (scene, lens + lens, lens.replace(".242", "nan")):
            with self.assertRaises(ValueError):
                grain_view(scene, invalid)

    def test_placed_spalls(self):
        placed, circles = fragments(self.fragments)
        self.assertGreater(len(placed), 100)
        # All large pieces must survive clearance checks against the scan.
        self.assertEqual([k for k, _ in placed[:len(BLOCKS)]], [b[0] for b in BLOCKS])
        ground = floor_patch()
        for i, (part, transform) in enumerate(placed):
            self.assertGreater(np.linalg.det(transform[:3, :3]), 0)
            points = self.fragments[part][1] @ transform[:3, :3] + transform[3, :3]
            gap = points[:, 1] - ground(points[:, 0], points[:, 2])
            self.assertLess(gap.min(), 0)
            self.assertGreater(gap.max(), 0)
            x, z, radius = circles[i]
            others = circles[:i]
            self.assertTrue(np.all(np.hypot(others[:, 0]-x, others[:, 1]-z) > radius+others[:, 2]))

    def test_ply_seams(self):
        for name, xyz, faces in self.fragments:
            with self.subTest(name), (self.directory / name).open() as f:
                for line in f:
                    if line.startswith("element vertex"):
                        count = int(line.split()[2])
                    if line.startswith("end_header"):
                        break
                vertices = np.loadtxt(f, max_rows=count)
                records = np.loadtxt(f, dtype=int)
                self.assertTrue((records[:, 0] == 3).all())
                corners = vertices[records[:, 1:]]
                np.testing.assert_array_equal(corners[:, :, :3], xyz[faces])
                # Undo the cement tile scale. Each face uses its largest planar projection.
                a, b, c = corners.transpose(1, 0, 2)
                e, h = b-a, c-a
                uv_area = abs(e[:, 3]*h[:, 4]-e[:, 4]*h[:, 3])*9.6*4.8
                area = abs(np.cross(e[:, :3], h[:, :3])).max(axis=1)
                np.testing.assert_allclose(uv_area, area, rtol=1e-10)

    def test_half_bore(self):
        name, xyz, faces = self.fragments[0]
        self.assertEqual(name, "rubble-tie.ply")
        a, b, c = xyz[faces].transpose(1, 0, 2)
        # Probe vertically through the open trough, countersink and unbroken pour.
        def hits(z):
            def area(p, q):
                return p[:, 0]*q[:, 2] - p[:, 2]*q[:, 0]

            delta = [-.11, 0, z] - a
            with np.errstate(divide="ignore", invalid="ignore"):
                u = area(delta, c-a)/area(b-a, c-a)
                v = area(b-a, delta)/area(b-a, c-a)
                inside = (u >= 0) & (v >= 0) & (u+v <= 1)
            return (a[inside, 1] + u[inside]*(b-a)[inside, 1] + v[inside]*(c-a)[inside, 1])

        self.assertEqual(len(hits(-.233)), 0)
        self.assertTrue(.14 < max(hits(-.222)) < .18)
        self.assertAlmostEqual(max(hits(-.204)), .18)


if __name__ == "__main__":
    unittest.main()
