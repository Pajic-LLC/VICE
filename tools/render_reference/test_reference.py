"""Exercise the reference metric and comparison contracts without a GPU."""

import copy
import tempfile
import unittest
from pathlib import Path

import numpy as np

from metrics import color_error, crop, display, hdr, temporal
from run import baseline_failures, frame_budget_failures


class ReferenceMetricsTest(unittest.TestCase):
    def test_linear_comparison_does_not_clip_hdr(self):
        reference = np.full((2, 2, 3), 2, dtype="f")
        candidate = np.full_like(reference, 3)
        self.assertEqual(color_error(reference, candidate)["mae"], 1)
        self.assertGreater(display(candidate, .25).mean(), display(reference, .25).mean())

    def test_motion_score_subtracts_matched_camera_signal(self):
        reference = np.array([0, .5, 1], dtype="f")[:, None, None, None] * np.ones((1, 2, 2, 3))
        aligned = temporal(reference, reference)
        self.assertEqual(aligned["mean_delta_error"], 0)
        self.assertGreater(aligned["mean_absolute_delta"], 0)
        self.assertGreater(temporal(reference, np.zeros_like(reference))["mean_delta_error"], 0)

    def test_invalid_readback_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            capture = Path(directory) / "frame.rgba16f"
            capture.write_bytes(b"1 1 0\n" + np.array([0, np.nan, 0, 1], dtype="<f2").tobytes())
            with self.assertRaises(ValueError):
                hdr(capture, 1, 1)
            with self.assertRaises(ValueError):
                hdr(capture, 2, 1)
            capture.write_bytes(b"1 1 0\n" + np.array([0, 2, 0, 1], dtype="<f2").tobytes())
            np.testing.assert_array_equal(hdr(capture, 1, 1), [[[0, 2, 0]]])
        with self.assertRaises(ValueError):
            crop(np.zeros((2, 2, 3)), [0, 0, 1.5, 1])

    def test_frame_budget_checks_p95_for_each_scene(self):
        scenes = {"under": {"steady_state": {"p95_render_ms": 16.6}},
                  "over": {"steady_state": {"p95_render_ms": 16.7}}}
        self.assertEqual([entry["scene"] for entry in frame_budget_failures(scenes, 60)], ["over"])

    def test_gate_rejects_changed_inputs_and_regression(self):
        identity = {"profile": {"samples": 64}, "blender": "Blender 4.5.2"}
        report = {**identity, "scenes": {"cornell": {"input_sha256": "id", "frame": {"mae": .2}}}}
        baseline = {**identity, "scenes": {"cornell": {"input_sha256": "id",
            "limits": {"frame/mae": {"max": .21}}}}}
        self.assertEqual(baseline_failures(report, baseline), [])
        regressed = copy.deepcopy(report)
        regressed["scenes"]["cornell"]["frame"]["mae"] = .25
        self.assertEqual(len(baseline_failures(regressed, baseline)), 1)
        regressed["scenes"]["cornell"]["input_sha256"] = "changed"
        with self.assertRaises(ValueError):
            baseline_failures(regressed, baseline)


if __name__ == "__main__":
    unittest.main()
