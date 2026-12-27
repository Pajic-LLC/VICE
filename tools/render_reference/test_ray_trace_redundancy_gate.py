import unittest
import numpy as np
from ray_trace_redundancy_gate import compare_images, prove_identity, package_name


class RayTraceReductionGateTests(unittest.TestCase):
    def test_exact_and_ulp_qualification(self):
        a = np.full((240, 320, 4), .5, dtype=np.float32)
        self.assertEqual(compare_images(a, a, 7)["changed_rgb_components"], 0)
        b = a.copy()
        b[0, 0, :3] += .00048828125
        self.assertEqual(compare_images(a, b, 9)["changed_rgb_components"], 3)
        with self.assertRaises(ValueError):
            compare_images(a, b, 7)
        b[1, 1, :3] += .002
        with self.assertRaises(ValueError):
            compare_images(a, b, 9)
        b = a.copy()
        b[:, :, :3] += .00048828125
        with self.assertRaises(ValueError):
            compare_images(a, b, 9)

    def test_nonfinite_vacuous_and_wrong_extent(self):
        a = np.full((3, 5, 4), .5)
        b = a.copy()
        b[0, 0, 1] = np.nan
        with self.assertRaises(ValueError):
            compare_images(a, b, 9)
        with self.assertRaises(ValueError):
            compare_images(a, b[:, 1:], 7)
        with self.assertRaises(ValueError):
            compare_images(np.zeros_like(a), np.zeros_like(a), 7)

    def test_identity_cannot_silently_fall_back(self):
        row = dict(frame="0", presentation_profile="balanced", shadow_ray="0", gi_active="1",
                   ray_instances="17", world_ticks="0", resident_instances="17",
                   cluster_candidates="17", legacy_color_draws="0", camera_x="0", camera_y="4.8",
                   camera_z="0", camera_qx="-.70710678", camera_qy="0", camera_qz="0",
                   camera_qw=".70710678")
        self.assertEqual(len(prove_identity([row], "balanced", 1)), 1)
        for change in (dict(gi_active="0"), dict(ray_instances="16"), dict(shadow_ray="1"),
                       dict(camera_y="nan"), dict(frame="1"), dict(presentation_profile="quarter")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                prove_identity([{**row, **change}], "balanced", 1)
        self.assertEqual(len(package_name("vice_runtime_ray_diffuse_gi")), 16)


if __name__ == "__main__":
    unittest.main()
