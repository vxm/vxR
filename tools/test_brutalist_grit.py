"""Geometry and regression checks for Sun Court's buried stones."""
import re
import unittest

import numpy as np

import brutalist_grit as grit


class GritTests(unittest.TestCase):
    def test_quartz_pair(self):
        # A/B comparisons must preserve all placements, lights and unrelated materials.
        def placement(text):
            return re.sub(r'    (?:color|subsurfaceBed) = [^\n]*\n', '', text)

        a, b = [(grit.OUT / name).read_text().split('\nnode\n')
                for name in ('fallen-grit.vx', 'fallen-quartz.vx')]
        self.assertEqual(len(a), len(b))
        counts = {"sand drifts": 0, "venus deposits": 0}
        self.assertEqual(sum('name = "quartz"' in node for node in a), 1)
        for opaque, crystal in zip(a, b):
            if 'type = "vxCamera"' in opaque:
                self.assertEqual(grit.spectral_camera(opaque), crystal)
                self.assertEqual(crystal.count("spectralTransport = 1"), 1)
                continue
            if 'name = "quartz"' in opaque:
                self.assertEqual(grit.packed_bed(opaque), crystal)
                packing = ('    sandGrainRadius = 0.000155\n    sandOptics = "quartzQS550"\n'
                           '    sandStain = "limonite"\n'
                           '    sandSurfaceTransport = 1\n')
                self.assertEqual(crystal.count(packing), 1)
                self.assertEqual(crystal.replace(packing, ''), opaque.replace('ior = 1.54', 'ior = 1.542')
                                 .replace('sandGrainSize = 0.0015', 'sandGrainSize = 0.00031'))
                continue
            if 'name = "milkyQuartz"' in opaque:
                self.assertNotIn('subsurfaceMeanFreePath', opaque)
                self.assertIn('subsurfaceOptics = "veinQuartz"', crystal)
                self.assertNotIn('subsurfaceMeanFreePath', crystal)
                self.assertIn('ior = 1.542', crystal)
                self.assertIn('roughBoundary = 1', crystal)
                self.assertIn('subsurfaceSandReturn = 1', crystal)
                self.assertIn(grit.finishes(True), (grit.OUT / 'fallen-quartz.vx').read_text())
                continue
            if 'shader = "milkyQuartz"' in opaque and 'type = "vxInstance"' in opaque:
                bed = "venus deposits" if 'name = "grain' in opaque else "sand drifts"
                self.assertIn(f'subsurfaceBed = "{bed}"', crystal)
                counts[bed] += 1
                color = re.search(r'color = (.*)', crystal)[1].split()
                self.assertEqual(len(color), 3)
                self.assertTrue(all(240 <= float(c) < 256 for c in color))
                self.assertEqual(placement(opaque), placement(crystal))
            else:
                self.assertEqual(opaque, crystal)
        self.assertEqual(counts, {"sand drifts": 321, "venus deposits": 1493})

    def test_sub_integer_tints(self):
        points = np.array([[.1, .2, .3, 0., 0., .02]])
        shapes = grit.prototypes()
        for seed in range(8):
            opaque, glass = next(grit.scatter(points, shapes, np.random.default_rng(seed)))
            for text in (opaque, glass):
                color = np.fromstring(re.search(r'color = (.*)', text)[1], sep=" ")
                self.assertEqual(len(color), 3)
                self.assertTrue(np.all(color != np.rint(color)))
                self.assertTrue(np.array_equal(color, np.ldexp(np.ldexp(color, -8), 8)))

    def test_diagonals(self):
        # Short AD, short BC and a tie (AD). Probe both halves of the cell.
        u, v = np.array([.75, .25]), np.array([.5, .5])
        for corners, expected in [([[0, 4], [0, 0]], [1, 0]),
                                  ([[0, 0], [0, 4]], [1, 0]),
                                  ([[0, 2], [2, 0]], [.5, .5])]:
            np.testing.assert_allclose(grit.bed_height(np.array(corners), u, v), expected)
        with self.assertRaises(ValueError):
            grit.bed_height(np.zeros((2, 2)), -.01, .1)

    def test_refinement(self):
        samples = np.array([[0, 2, 4], [4, 6, 8]])
        height = grit.refine(samples)
        np.testing.assert_array_equal(height, np.arange(5) + 2*np.arange(3)[:, None])

    def test_shapes(self):
        for points, faces, _ in grit.prototypes():
            a, b, c = points[faces].transpose(1, 0, 2)
            normals = np.cross(b-a, c-a)
            self.assertTrue((np.einsum('ij,ij->i', a, normals) > 0).all())
            edges = {(i, j) for tri in faces for i, j in zip(tri, np.roll(tri, 1))}
            self.assertEqual(len(edges), 3*len(faces))
            self.assertTrue(all((j, i) in edges for i, j in edges))

    def test_separation(self):
        # Overlapping sites straddle cell boundaries, including at x = 0.
        points = np.array([[-.1, 0, -.1], [.1, 0, .1], [1.9, 0, 1.9],
                           [2.1, 0, 2.1], [2.1, 0, 5.]])
        self.assertEqual(list(grit.separate(points, np.ones(5))), [0, 2, 4])

    @staticmethod
    def scan(scene):
        transform = re.search(r'name = "venus"[^}]*?transform = \[(.*?)\]', scene)[1]
        v, t = grit.fallen.mesh(np.fromstring(transform, sep=" ").reshape(4, 4))
        x, z = [np.arange(col.min()-.08, col.max()+.08, .008) for col in (v[:, 0], v[:, 2])]
        x, z = [np.linspace(a[0], a[-1], 2*len(a)-1) for a in (x, z)]
        return v, t, x, z

    def test_deposit_rim(self):
        scene = (grit.OUT/'fallen-grit.vx').read_text()
        v, t, x, z = self.scan(scene)
        metal = grit.envelope(v, t, x, z)
        with (grit.OUT/'grit-sand.ply').open() as f:
            for line in f:
                if line.startswith("element vertex"):
                    n = int(line.split()[2])
                if line.startswith("end_header"):
                    break
            points = np.loadtxt(f, max_rows=n)
            indices = np.loadtxt(f, dtype=int)[:, 1:]
        # An edge with only one adjacent triangle lies on a patch boundary.
        edges = np.concatenate([indices[:, [0, 1]], indices[:, [1, 2]], indices[:, [2, 0]]])
        edges, count = np.unique(np.sort(edges, axis=1), axis=0, return_counts=True)
        self.assertLessEqual(count.max(), 2)
        u, y, w = points[np.unique(edges[count == 1])].T
        i = np.rint((u-x[0])/grit.SPACING).astype(int)
        j = np.rint((w-z[0])/grit.SPACING).astype(int)
        bed = grit.floor_patch()
        self.assertTrue(len(y) and np.all(y <= np.maximum(metal[j, i], bed(u, w)) + 1e-9))

    def test_scene_placements(self):
        control = (grit.OUT/'fallen.vx').read_text()
        scene = (grit.OUT/'fallen-grit.vx').read_text()
        self.assertTrue(scene.startswith(control.rsplit('\nnode\n', 1)[0]))
        x, z, top = grit.grain_support(*self.scan(scene))
        ground = grit.floor_patch()
        shapes = grit.prototypes()
        counts = [0, 0]
        nodes = re.findall(r'name = "(stone|grain)\d+"[^}]+source = "clast(\d+)"[^}]+transform = \[(.+?)\]', scene)
        self.assertEqual(len(nodes), scene.count('type = "vxInstance"'))
        for kind, index, placement in nodes:
            m = np.fromstring(placement, sep=" ").reshape(4,4)
            p, f, quartz = shapes[int(index)]
            self.assertGreater(np.linalg.det(m[:3,:3]), 0)
            p = p@m[:3,:3] + m[3,:3]
            if kind == 'stone':
                gaps = p[:,1] - ground(p[:,0], p[:,2])
                self.assertTrue(.31 <= -gaps.min()/np.ptp(gaps) <= .74)
                counts[quartz] += 1
            else:
                # A surface point strictly inside the convex grain proves
                # contact even if the support is not locally planar.
                u, _, w = m[3,:3]
                i, j = np.argmin(abs(x-u)), np.argmin(abs(z-w))
                self.assertLess(abs(x[i]-u) + abs(z[j]-w), 1e-12)
                y = top[j,i]
                a, b, c = (p-[u, y, w])[f].transpose(1, 0, 2)
                self.assertTrue((np.einsum('ij,ij->i', a, np.cross(b-a, c-a)) > 0).all())
        self.assertTrue(all(counts))
        self.assertGreater(len(nodes), sum(counts))


if __name__ == '__main__':
    unittest.main()
