"""Check sand coverage and rock contact on the Sun Court placements."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import numpy as np

from brutalist_caps import cap, write_caps
from brutalist_drift import BASE, sorting
from brutalist_grit import floor_patch
from brutalist_rubble import write_prototypes
from brutalist_scree import BLOCKS, fragments


class SandCapTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = TemporaryDirectory()
        cls.addClassCleanup(directory.cleanup)
        cls.directory = Path(directory.name)
        cls.models = write_prototypes(cls.directory)
        cls.placed, _ = fragments(cls.models)

    def test_contact(self):
        ground = floor_patch()
        covered = []
        for i, (part, tr) in enumerate(self.placed[:len(BLOCKS)]):
            _, vertices, faces = self.models[part]
            patch = cap(vertices, faces, tr, ground, 8488+i)
            if patch is None:
                continue
            covered.append(i)
            xyz, triangles = patch
            self.assertTrue((xyz[:, 1] > ground(xyz[:, 0], xyz[:, 2])).all())
            a, b, c = xyz[triangles].transpose(1, 0, 2)
            n = np.cross(b-a, c-a)
            self.assertTrue((n[:, 1] > np.linalg.norm(n, axis=1)*np.cos(np.deg2rad(34))).all())

            # Check the actual vertex positions and boundary against the
            # untransformed concrete, including the broken form-tie recess.
            local = (xyz-tr[3, :3]) @ np.linalg.inv(tr[:3, :3])
            delta = local[:, 1] - vertices[:, 1].max()
            self.assertGreater(delta.max(), 0)
            self.assertLess(delta.max()*np.linalg.norm(tr[1, :3]), .009)
            edges = np.vstack([triangles[:, [i, (i+1)%3]] for i in range(3)])
            pairs, count = np.unique(np.sort(edges, axis=1), axis=0, return_counts=True)
            self.assertTrue((delta[pairs[count == 1]] < 0).all())
            top = faces[(vertices[:, 1] == vertices[:, 1].max())[faces].all(axis=1)]
            v = vertices[:, [0, 2]][top]
            p = local[:, [0, 2]]
            inside = np.ones((len(v), len(p)), dtype=bool)
            for j in range(3):
                x, z = (v[:, j, None] - p).transpose(2, 0, 1)
                dx, dz = (v[:, (j+1)%3] - v[:, j]).T
                inside &= x*dz[:, None] <= z*dx[:, None] + 1e-13
            self.assertTrue(inside.any(axis=0).all())
        self.assertIn(0, covered)
        self.assertIn(5, covered)
        self.assertLess(len(covered), len(BLOCKS))

    def test_sorting(self):
        clean = sorting(self.models, [], 64)
        wind = sorting(self.models, self.placed, 64)
        self.assertTrue(np.isfinite(wind).all() and 0 <= wind.min() < BASE < wind.max() <= 1)
        np.testing.assert_array_equal(wind[[0, -1]], BASE)
        np.testing.assert_array_equal(wind[:, [0, -1]], BASE)
        self.assertTrue(np.all(wind >= clean))
        self.assertGreater((wind - clean).max(), .15)
        self.assertLess(np.mean(wind - clean > .01), .1)
        np.testing.assert_array_equal(wind, sorting(self.models, self.placed[::-1], 64))

    def test_export(self):
        path = self.directory / "scree-caps.ply"
        scene = write_caps(self.directory, self.models, self.placed)
        self.assertIn('shader = "quartz"', scene)
        self.assertIn('color = 161 98 33', scene)
        data = path.read_bytes()
        self.assertEqual(scene, write_caps(self.directory, self.models, self.placed))
        self.assertEqual(data, path.read_bytes())
        self.assertEqual(write_caps(self.directory, self.models, []), "")


if __name__ == "__main__":
    unittest.main()
