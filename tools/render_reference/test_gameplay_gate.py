import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
import subprocess
import sys

from PIL import Image
from gameplay_gate import check_approval, compare, digest


class GameplayGateTest(unittest.TestCase):
    def setUp(self):
        self.scratch = TemporaryDirectory()
        self.addCleanup(self.scratch.cleanup)
        self.root = Path(self.scratch.name)
        self.spec = {
            "version":1, "motion_frames":3, "size":[32,32], "backend":"metal", "exposure":1,
            "views":{"gallery":{"route":"walk", "tick":120, "ray_shadow":True,
                                "regions":{"shop":[.25,.25,.5,.5]}}},
            "limits":{"mean_error":.035, "fraction_over_24_levels":.13, "motion_error":.044},
        }

    def capture(self, name, profile="standard", painted=False, flicker=False):
        directory = self.root/name
        directory.mkdir()
        pixels = Image.new("RGB",(32,32),(55,70,80))
        if painted:
            pixels.paste((170,10,15),(8,8,16,16))
        path = directory/"gallery.png"
        pixels.save(path)
        motion = []
        for index in range(2):
            sample = directory / f"gallery-motion-{index}.png"
            image = Image.new("RGB",(32,32),(55,70,80))
            if flicker and index == 1:
                image.paste((230,230,230),(8,8,16,16))
            image.save(sample)
            motion.append(digest(sample))
        receipt = {
            "version":1,"renderer_contract":1,"size":[32,32],"backend":"metal",
            "profile":profile,"exposure":1,"routes":{"walk":{"tape_sha256":"fixed"}},
            "frames":{"gallery":{
                "tick":120,"route":"walk","gi_active":True,"ray_shadow":True,
                "sky":"clear","image_sha256":digest(path),"motion_sha256":motion,
                "camera_xyz":[0,1.6,0],"camera_quaternion":[0,0,0,1],
            }},
        }
        (directory/"capture.json").write_text(json.dumps(receipt))
        return directory

    def test_same_native_frame_passes(self):
        self.assertTrue(compare(self.spec,self.capture("ref"),self.capture("new"))["ok"])

    def test_p95_budget_requires_measured_timing_and_rejects_slow_routes(self):
        self.spec["max_p95_render_ms"] = 33.33
        baseline, candidate = self.capture("ref"), self.capture("new")
        self.assertIn("walk: missing valid P95 render time", compare(self.spec, baseline, candidate)["failures"])
        receipt_path = candidate / "capture.json"
        receipt = json.loads(receipt_path.read_text())
        for elapsed, accepted in ((41.0, False), (33.0, True)):
            receipt["timings"] = {"walk": {"p95_render_ms": elapsed}}
            receipt_path.write_text(json.dumps(receipt))
            self.assertEqual(compare(self.spec, baseline, candidate)["ok"], accepted)

    def test_small_storefront_regression_fails_region(self):
        report = compare(self.spec,self.capture("ref"),self.capture("new",painted=True))
        self.assertFalse(report["ok"])
        self.assertTrue(all("gallery/shop" in message for message in report["failures"]))

    def test_transient_storefront_change_fails_with_matching_final_frame(self):
        report = compare(self.spec,self.capture("ref"),self.capture("new",flicker=True))
        self.assertFalse(report["ok"])
        self.assertTrue(all("gallery/shop: motion_error" in message for message in report["failures"]))

    def test_preview_profile_is_rejected(self):
        with self.assertRaisesRegex(ValueError,"standard-profile"):
            compare(self.spec,self.capture("ref"),self.capture("new",profile="probes"))

    def test_duplicate_material_ids_stop_before_cooking(self):
        entry = {"id":"00000000-0000-0000-0000-000000000001"}
        mapping = self.root/"materials.json"
        mapping.write_text(json.dumps({"limestone":entry,"glass":entry}))
        tool = Path(__file__).resolve().parents[1]/"blender_export/stage_material.py"
        result = subprocess.run([sys.executable,tool,self.root,self.root/"out",mapping],
                                capture_output=True,text=True)
        self.assertNotEqual(result.returncode,0)
        self.assertIn("shared by 'limestone' and 'glass'",result.stderr)
        self.assertFalse((self.root/"out").exists())

    def test_missing_asset_approval_blocks_identical_frames(self):
        baseline = self.capture("ref")
        review = {"version":1,"reviewer":"Art review","approval_reference":"review-1",
                  "build_sha256":"candidate","baseline_sha256":digest(baseline/"capture.json"),
                  "reviews":{"vegetation":{"status":"pending"}}}
        with self.assertRaisesRegex(ValueError,"review pending"):
            check_approval(review,"candidate",baseline,["vegetation"])


if __name__ == "__main__":
    unittest.main()
