"""Regression coverage for authored and fallback glass roughness."""

import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "blender_export"))
from stage_material import stage


class ArchitecturalGlassCalibrationTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.mapping = {"id": "52481ee7-37e2-4a92-921f-3db6eb6df80a",
                        "uv": "UVMap", "channels": {}, "surface": "architectural_glass"}
        roughness = self.root / "linear.png"
        Image.new("RGB", (1, 1), (15, 96, 177)).save(roughness)
        asset = roughness.read_bytes()
        self.doc = {"schema": "vice.blender.scene", "version": 1,
                    "materials": {"pane": {}}, "warnings": [],
                    "images": {"roughness": {"source": "FILE", "color_space": "Non-Color", "files": [{
                        "path": roughness.name, "bytes": len(asset), "sha256": hashlib.sha256(asset).hexdigest()}]}}}
        (self.root / "scene.vice.json").write_text(json.dumps(self.doc), encoding="utf-8")

    def stage(self, **kw):
        asset = stage(self.root, self.root / "staged", "pane", {**self.mapping, **kw})
        return dict(line.split(" ", 1) for line in asset.read_text().splitlines())

    def test_unmapped_architectural_glass_has_a_clear_reflection_default(self):
        self.assertEqual(self.stage()["roughness"], "0.1")
        for surface in ("opaque", "blend", "thin_foliage", "water"):
            with self.subTest(surface=surface):
                self.assertEqual(self.stage(surface=surface)["roughness"], "1")
        self.assertEqual(self.stage(surface="window_room", room_depth_ratio=1.3, room_seed=81)["roughness"], "0.1")

    def test_explicit_roughness_including_frosted_glass_is_preserved(self):
        for roughness in (0, 0.3, 1):
            with self.subTest(roughness=roughness):
                self.assertEqual(self.stage(roughness=roughness)["roughness"], str(roughness))

    def test_roughness_map_is_not_scaled_down_by_the_glass_default(self):
        channels = {"roughness": {"image": "roughness", "component": "G"}}
        mapped = self.stage(channels=channels)
        self.assertEqual(mapped["roughness"], "1")
        texture = self.root / "staged" / "textures" / (mapped["orm_texture"] + ".png")
        with Image.open(texture) as orm:
            self.assertEqual(orm.getpixel((0, 0)), (255, 96, 255))
        self.assertEqual(self.stage(channels=channels, roughness=.4)["roughness"], "0.4")


if __name__ == "__main__":
    unittest.main()
