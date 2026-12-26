"""Portable metric/guard tests only; native shader output is a separate gate."""
from copy import deepcopy
import unittest

import numpy as np

from indirect_contact_gate import (WIDTH, HEIGHT, HEIGHT_ABOVE_FLOOR, FOV, POSTS,
                                   SUN_CONTACT_BANDS, capture_cases, capture_identity,
                                   contact_bands, sun_contact_bands, validate_paired,
                                   validate_sun_contact)


class ContactGateTests(unittest.TestCase):
    def test_actual_metric_regions_do_not_include_post_or_mirror_sun(self):
        metre = 2. * HEIGHT_ABOVE_FLOOR * np.tan(np.deg2rad(FOV/2.)) / HEIGHT
        x = (np.arange(WIDTH) + .5 - WIDTH/2.) * metre
        z = (np.arange(HEIGHT) + .5 - HEIGHT/2.) * metre
        image = np.ones((HEIGHT, WIDTH, 4), dtype=np.float32)
        # Synthetic metric fixture only: CPU masks at the authored post
        # projections, not a simulated GPU shader or native evidence.
        grounded = (z >= -.233) & (z <= -.065)
        raised = (z >= -.568) & (z <= -.275)
        image[np.ix_(grounded, abs(x - POSTS["grounded"]) <= .30)] = .05
        image[np.ix_(raised, abs(x - POSTS["floating"]) <= .30)] = .05
        bands = sun_contact_bands(image)
        self.assertLess(bands["grounded"]["near_downsun"][1], .1)
        self.assertGreater(bands["grounded"]["near_upsun"][1], .9)
        self.assertGreater(bands["floating"]["near_downsun"][1], .9)
        self.assertLess(bands["floating"]["raised_cast"][1], .1)
        self.assertGreater(bands["grounded"]["raised_cast"][1], .9)
        self.assertEqual(bands["open_floor"]["near_downsun"][1], 1.)
        self.assertEqual(contact_bands(image)["open_floor"]["near"][1], 1.)

    def test_profile_and_pairing_fail_closed(self):
        row = dict(presentation_profile="balanced", camera_x="0", camera_y="4.8", camera_z="0",
                   camera_qx="-.707107", camera_qy="0", camera_qz="0", camera_qw=".707107",
                   world_ticks="0", ray_instances="3", shadow_ray="0")
        identity = capture_identity(row, "balanced")
        validate_paired({"a": {"capture": identity}, "b": {"capture": identity.copy()}})
        for key in row:
            altered = row.copy()
            altered[key] = "nan"
            with self.subTest(key=key), self.assertRaises(ValueError):
                capture_identity(altered, "balanced")
        with self.assertRaises(ValueError):
            capture_identity(dict(row, shadow_ray="1"), "balanced")
        with self.assertRaises(ValueError):
            capture_identity(row, "standard")
        for changed in (dict(row, camera_y="4.5"), dict(row, camera_qx="0")):
            with self.assertRaises(ValueError):
                capture_identity(changed, "balanced")
        with self.assertRaises(ValueError):
            validate_paired({"a": {"capture": identity},
                             "b": {"capture": dict(identity, camera_x="1")}})
        with self.assertRaises(ValueError):
            capture_identity({k: v for k, v in row.items() if k != "ray_instances"}, "balanced")

    def test_sun_cases_and_controls(self):
        self.assertEqual(capture_cases("explicit-sun"), (("direct-control", "", 4),))
        with self.assertRaises(ValueError):
            capture_cases("panorama", True)
        labels = [case[0] for case in capture_cases("explicit-sun", True)]
        identity = dict(presentation_profile="balanced", camera_x="0", camera_y="4.8", camera_z="0",
                        camera_qx="-.707107", camera_qy="0", camera_qz="0", camera_qw=".707107",
                        world_ticks="0", ray_instances="3", shadow_ray="0")
        def stage():
            bands = {post: {name: [1., 1., 1.] for name, _, _ in SUN_CONTACT_BANDS} for post in POSTS}
            bands["grounded"]["near_downsun"] = [.05] * 3
            bands["floating"]["raised_cast"] = [.05] * 3
            return {"capture": identity.copy(), "sun_rgb": bands, "ray_instances": 3}
        summary = {label: stage() for label in labels}
        validate_sun_contact(summary)
        for label, post, band, colour in (
            ("directional-visibility", "grounded", "near_downsun", [1.] * 3),
            ("direct-control", "floating", "near_downsun", [.1] * 3),
            ("direct-control", "open_floor", "raised_cast", [0.] * 3),
            ("direct-ao-off", "open_floor", "far_downsun", [.75] * 3),
        ):
            broken = deepcopy(summary)
            broken[label]["sun_rgb"][post][band] = colour
            with self.subTest(label=label, post=post, band=band), self.assertRaises(ValueError):
                validate_sun_contact(broken)
        broken = deepcopy(summary)
        broken["full-ao"]["ray_instances"] = 2
        with self.assertRaises(ValueError):
            validate_sun_contact(broken)

    def test_invalid_image_and_nonfinite_roi(self):
        with self.assertRaises(ValueError):
            contact_bands(np.zeros((10, 10, 4)))
        with self.assertRaises(RuntimeError):
            sun_contact_bands(np.full((HEIGHT, WIDTH, 4), np.nan))


if __name__ == "__main__":
    unittest.main()
