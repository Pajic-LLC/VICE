"""Verify that leaf geometry preserves the UV-mapped source surface."""

import unittest

import numpy as np

from leaf_geometry import bake_silhouette


class LeafGeometryTests(unittest.TestCase):
    def setUp(self):
        self.vertices = np.array([
            [0,0,0, 0,0,1, 0,0], [1,0,0, 0,0,1, 1,0],
            [1,1,0, 0,0,1, 1,1], [0,1,0, 0,0,1, 0,1],
        ], dtype="f")
        self.indices = np.array([[0,1,2], [0,2,3]])

    def test_opaque_interior_keeps_the_source_triangles(self):
        points, triangles = bake_silhouette(self.vertices, self.indices, np.ones((32,32)))
        np.testing.assert_array_equal(points[triangles], self.vertices[self.indices])

    def test_cutout_turns_into_an_indexed_hole(self):
        mask = np.ones((64,64), dtype="f")
        mask[16:48, 16:48] = 0
        points, triangles = bake_silhouette(self.vertices, self.indices, mask)
        np.testing.assert_array_equal(points[:, :2], points[:, -2:])
        faces = points[triangles, :3]
        normals = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
        self.assertTrue(np.all(normals[:, 2] > 0))
        # Eight-texel contours round corners at this small source resolution.
        self.assertAlmostEqual(float(normals[:, 2].sum() * .5), .75, delta=.01)


if __name__ == "__main__":
    unittest.main()
