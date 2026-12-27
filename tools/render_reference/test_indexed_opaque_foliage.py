"""Explicit geometry-only V6 material mapping; no alpha-card admission."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "blender_export"))
from stage_material import stage


class IndexedOpaqueFoliageTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.mapping = dict(id="52481ee7-37e2-4a92-921f-3db6eb6df80a", uv="UVMap",
                            surface="opaque_thin_foliage", channels={
                                "roughness": {"image": "packed", "component": "G"},
                                "occlusion": {"image": "packed", "component": "R"},
                                "optical_thickness": {"image": "packed", "component": "B"}})
        image = self.root / "packed.png"
        Image.new("RGB", (4, 4), (177, 138, 91)).save(image)
        raw = image.read_bytes()
        self.doc = dict(schema="vice.blender.scene", version=1, materials={"leaf": {}}, warnings=[],
                        images={"packed": dict(source="FILE", color_space="Non-Color", files=[{
                            "path": image.name, "bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}])})

    def emit(self, **changes):
        (self.root / "scene.vice.json").write_text(json.dumps(self.doc))
        asset = stage(self.root, self.root / "staged", "leaf", {**self.mapping, **changes})
        return dict(line.split(" ", 1) for line in asset.read_text().splitlines())

    def test_indexed_mode_preserves_linear_packed_channels_and_opaque_contract(self):
        mat = self.emit()
        self.assertEqual(mat["vice-render-material"], "6")
        self.assertEqual(mat["fragment"], "vice_gpu_pbr_fs")
        self.assertEqual(mat["metallic"], "0.0")
        texture = self.root / "staged" / "textures" / (mat["orm_texture"] + ".png")
        with Image.open(texture) as pixels:
            self.assertEqual(pixels.getpixel((0, 0)), (177, 138, 91))
        self.assertIn("color_space linear", texture.with_suffix(".vtex").read_text())

    def test_reject_mask_or_metal_and_require_real_linear_optical_channel(self):
        for changes in ({"metallic": .3}, {"base_factor": [1, 1, 1, .5]}, {"channels": {}},
                        {"channels": {**self.mapping["channels"], "alpha": {"image": "packed", "component": "R"}}}):
            with self.subTest(**changes):
                with self.assertRaises(ValueError):
                    self.emit(**changes)
        self.doc["images"]["packed"]["color_space"] = "sRGB"
        with self.assertRaises(ValueError):
            self.emit()

    def test_legacy_mode_unchanged(self):
        mat = self.emit(surface="thin_foliage")
        self.assertEqual(mat["vice-render-material"], "5")
        self.assertEqual(mat["fragment"], "vice_thin_foliage_fs")


if __name__ == "__main__":
    unittest.main()
