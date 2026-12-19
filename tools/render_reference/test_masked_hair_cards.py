"""Tests for the explicit masked hair card authoring contract."""
import hashlib
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "blender_export"))
from stage_material import stage


class MaskedHairCardTests(unittest.TestCase):
    def setUp(self):
        scratch = TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)
        self.mask = self.root / "alpha.png"
        self.asset_id = "00000000-0000-4000-8000-000000000456"
        self.mapping = {"surface": "masked_hair_cards", "id": self.asset_id, "uv": "Strands",
                        "channels": {"alpha": {"image": "strands", "component": "A"}}}

    def save_mask(self, alphas):
        image = Image.new("RGBA", (2, 2), (100, 90, 80, 255))
        alpha = Image.new("L", image.size)
        alpha.putdata(alphas)
        image.putalpha(alpha)
        image.save(self.mask)
        data = self.mask.read_bytes()
        document = {"schema": "vice.blender.scene", "version": 1, "materials": {"ribbon": {}},
                    "images": {"strands": {"source": "FILE", "color_space": "sRGB",
                        "files": [{"path": self.mask.name, "sha256": hashlib.sha256(data).hexdigest(),
                                   "bytes": len(data)}]}}, "warnings": []}
        (self.root / "scene.vice.json").write_text(json.dumps(document), encoding="utf-8")

    def stage_with(self, **updates):
        return stage(self.root, self.root / "assets", "ribbon", {**self.mapping, **updates})

    def test_stages_an_opt_in_mask_and_retains_alpha(self):
        samples = [0, 127, 128, 255]
        self.save_mask(samples)
        text = self.stage_with(alpha_cutoff=.5, metallic=0).read_text()
        self.assertIn("vice-render-material 5", text)
        self.assertIn("fragment vice_masked_hair_card_fs", text)
        self.assertIn("metallic 0", text)
        source = next(line.split()[1] for line in text.splitlines() if line.startswith("base_color_texture "))
        textures = self.root / "assets" / "textures"
        self.assertIn("alpha_coverage 0.5", (textures / f"{source}.vtex").read_text())
        with Image.open(textures / f"{source}.png") as cooked:
            self.assertEqual(list(cooked.getchannel("A").getdata()), samples)

    def test_rejects_degenerate_masks_and_non_dielectric_overrides(self):
        self.save_mask([0, 0, 255, 255])
        for changes, reason in (
            ({"channels": {}}, "explicit linear alpha"),
            ({"metallic": .15}, "dielectric"),
            ({"alpha_cutoff": .3}, "0.5 coverage cutoff"),
            ({"base_factor": [1, 1, 1, .8]}, "base alpha factor of 1"),
        ):
            with self.subTest(changes=changes), self.assertRaisesRegex(ValueError, reason):
                self.stage_with(**changes)
        for samples in ([0, 40, 80, 100], [150, 170, 190, 255]):
            self.save_mask(samples)
            with self.assertRaisesRegex(ValueError, "covered and clear"):
                self.stage_with()


if __name__ == "__main__":
    unittest.main()
