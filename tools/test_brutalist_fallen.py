"""Small analytical tests for the fallen Venus study, with no scan or render."""
import unittest

import numpy as np

from brutalist_fallen import pose, settle
from vertical_envelope import envelope


class FallenVenusTests(unittest.TestCase):
    def test_tilted_surface_and_overhang(self):
        # Two triangles form y = x + 2z. A reversed triangle sits above half
        # the rectangle. The diagonal is shared and the exterior stays empty.
        vertices = [[0, 0, 0], [2, 2, 0], [2, 4, 1], [0, 2, 1],
                    [0, 5, 0], [2, 5, 0], [0, 5, 1]]
        faces = [[6, 5, 4], [0, 1, 2], [0, 2, 3]]
        x, z = np.arange(-1, 4, .5), np.arange(0, 1.25, .25)
        u, v = np.meshgrid(x, z)
        expected = np.where(u + 2*v <= 2, 5, u + 2*v)
        expected[(u < 0) | (u > 2)] = np.nan
        height = envelope(vertices, faces, x, z)
        self.assertEqual(height.dtype, np.float64)
        np.testing.assert_allclose(height, expected)
        reverse = envelope(vertices, faces, x[::-1], z[::-1])
        np.testing.assert_allclose(reverse, expected[::-1, ::-1])

    def test_no_support_on_vertical_faces(self):
        wall = [[0, 1, 0], [0, 1, 1], [0, 2, 0]]
        for faces in ([], [[0, 1, 2]], [[0, 1, 1]]):
            self.assertTrue(np.isnan(envelope(wall, faces, [0], [0, .5, 1])).all())

    def test_pose_preserves_waist_scale_and_handedness(self):
        middle = (1.25, .3, -2.)
        m = pose(27, -11, 39, middle)
        np.testing.assert_allclose([0, 2, 0, 1] @ m, (*middle, 1), atol=1e-14)
        rotation = m[:3, :3] / 2.08
        np.testing.assert_allclose(rotation @ rotation.T, np.eye(3), atol=1e-14)
        self.assertAlmostEqual(np.linalg.det(rotation), 1)
        flat = pose(0, 0, 0, middle)
        np.testing.assert_allclose(flat[1, :3], [-2.08, 0, 0])
        np.testing.assert_allclose(flat[2, :3], [0, 0, -2.08])

    def test_repose_propagates_from_a_dry_point(self):
        # Eight-neighbour drainage permits sqrt(2) times the height change
        # diagonally. A dry centre limits the surrounding sand over many steps.
        supply = np.full((7, 9), .25)
        supply[3, 4] = 0
        z, x = np.abs(np.mgrid[-3:4, -4:5])
        distance = abs(x-z) + np.sqrt(2)*np.minimum(x, z)
        expected = np.minimum(supply, distance*.1*np.tan(np.deg2rad(31)))
        height = settle(np.zeros_like(supply), supply, .1)
        np.testing.assert_allclose(height, expected, atol=1e-14)

    def test_sheltered_sand_stays_while_exposed_sand_drains(self):
        rock = np.zeros((7, 7))
        rock[2:5, 2:5] = .2
        rock[3, 3] = .04
        supply = np.zeros_like(rock)
        supply[3, 3] = supply[2, 2] = .1
        expected = rock.copy()
        expected[3, 3] += .1
        np.testing.assert_allclose(settle(rock, supply, .01), expected)

    def test_invalid_input_cannot_stall_relaxation(self):
        bed = np.zeros((3, 3))
        for data, spacing in [(bed, 0), (bed, -1), (bed, np.nan), (bed + np.nan, .01)]:
            with self.assertRaises(ValueError):
                settle(bed, data, spacing)


if __name__ == "__main__":
    unittest.main()
