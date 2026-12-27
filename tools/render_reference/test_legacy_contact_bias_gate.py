"""Portable stock-source and metric tests; native rendering is gated separately."""
from copy import deepcopy
from pathlib import Path
import re
import tempfile
import unittest

import numpy as np

from indirect_contact_gate import WIDTH, HEIGHT, HEIGHT_ABOVE_FLOOR, FOV, POSTS
from legacy_contact_bias_gate import (ROOT, STOCK_FILES, STOCK_MATERIAL_ID, digest,
                                      stock_fixture, validate_improvement, visibility_from_frames)


def body(source, name):
    start = re.search(r"(?m)^\w+\s+" + name + r"\s*\(", source).start()
    first = source.index("{", start)
    end = first
    balance = 1
    while balance:
        end += 1
        balance += (source[end] == "{") - (source[end] == "}")
    return re.sub(r"\s+", "", source[first:end + 1])


class LegacyContactTests(unittest.TestCase):
    def test_exact_shared_metric_receiver_plane_kernel(self):
        shaders = ROOT / "assets/shaders"
        legacy, direct, indexed = [(shaders / name).read_text() for name in
                                   ("vice_project_surface.hlsl", "vice_surface_v3.hlsl",
                                    "vice_gpu_pbr_surface.hlsl")]
        for name in ("directional_shadow_matrix", "directional_shadow_cascade_visibility"):
            self.assertEqual(body(legacy, name), body(direct, name))
            self.assertEqual(body(legacy, name), body(indexed, name))
        self.assertIn("shadow_camera_forward.w > 0.5", legacy)
        # Same 9-tap loop, no extra ray/AO pass or resource binding.
        self.assertNotIn("shadow_metadata.w", body(legacy, "directional_shadow_cascade_visibility"))

    def test_stock_asset_bytes_and_actual_world_bindings(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            shader = ROOT / "assets/shaders/vice_project_surface.hlsl"
            a = stock_fixture(root / "closed", shader, True, 1.5)
            b = stock_fixture(root / "open", shader, False, 1.5)
            for relative, expected in STOCK_FILES.items():
                self.assertEqual(digest(root / "closed/assets" / relative), expected)
                self.assertEqual(digest(root / "open/assets" / relative), expected)
            self.assertEqual(a["shader_sha256"], digest(shader))
            self.assertNotEqual(a["world_sha256"], b["world_sha256"])
            self.assertEqual((root / "closed/assets/worlds/scene.vworld").read_text().count(STOCK_MATERIAL_ID), 4)
            self.assertEqual((root / "open/assets/worlds/scene.vworld").read_text().count(STOCK_MATERIAL_ID), 2)

    def test_synthetic_metric_and_same_surface_failure_guard(self):
        meter = 2. * HEIGHT_ABOVE_FLOOR * np.tan(np.deg2rad(FOV/2.)) / HEIGHT
        x = (np.arange(WIDTH) + .5 - WIDTH/2.) * meter
        z = (np.arange(HEIGHT) + .5 - HEIGHT/2.) * meter
        # Synthetic variable albedo demonstrates the subtraction/normalization,
        # not actual native output. The stock texture is nonuniform.
        ambient = np.full((HEIGHT, WIDTH, 4), .025, dtype=np.float32)
        ambient[:, ::2, :3] = .0125
        direct = ambient * 20.
        direct[:, :, 3] = 1.
        open_lit = ambient + direct
        before_direct, after_direct = direct.copy(), direct.copy()
        grounded = (z >= -.233) & (z <= -.065)
        raised = (z >= -.568) & (z <= -.275)
        before_direct[np.ix_(raised, abs(x - POSTS["floating"]) <= .30)] *= .05
        after_direct[np.ix_(raised, abs(x - POSTS["floating"]) <= .30)] *= .05
        after_direct[np.ix_(grounded, abs(x - POSTS["grounded"]) <= .30)] *= .05
        before = visibility_from_frames(ambient + before_direct, ambient, open_lit, ambient)
        after = visibility_from_frames(ambient + after_direct, ambient, open_lit, ambient)
        validate_improvement(before, after)
        with self.assertRaises(ValueError):
            validate_improvement(before, before)
        broken = deepcopy(after)
        broken["floating"]["near_downsun"] = [.1] * 3
        with self.assertRaises(ValueError):
            validate_improvement(before, broken)
        mismatched_ambient = ambient.copy()
        mismatched_ambient[np.ix_(grounded, abs(x - POSTS["grounded"]) <= .30)] += .01
        with self.assertRaises(RuntimeError):
            visibility_from_frames(ambient + after_direct, mismatched_ambient, open_lit, ambient)
        with self.assertRaises(RuntimeError):
            visibility_from_frames(ambient + after_direct, ambient, ambient, ambient)

if __name__ == "__main__":
    unittest.main()
