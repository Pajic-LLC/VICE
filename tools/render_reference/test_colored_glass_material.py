"""Authoring guardrails for the opt-in colored dielectric."""

from pathlib import Path
import hashlib
import json
import tempfile
import unittest

from PIL import Image

from stage_material import stage


class ColoredGlassMaterials(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.base = Path(directory.name)
        source = self.base / "test.png"
        Image.new("RGBA", (2, 1), (210, 75, 140, 53)).save(source)
        data = source.read_bytes()
        doc = {"schema": "vice.blender.scene", "version": 1, "warnings": [],
               "materials": {"Pane": {}}, "images": {"test": {
                   "source": "FILE", "color_space": "sRGB",
                   "files": [{"path": source.name, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}]}}}
        (self.base / "scene.vice.json").write_text(json.dumps(doc), encoding="utf-8")
        self.mapping = {"id": "529bea8e-e11d-46db-9dcd-fdeea24af730", "uv": "UVMap",
                        "surface": "colored_architectural_glass", "channels": {}}

    def stage(self, **overrides):
        sidecar = stage(self.base, self.base / "out", "Pane", {**self.mapping, **overrides})
        fields = dict(line.split(" ", 1) for line in sidecar.read_text().splitlines())
        with Image.open(self.base / "out" / "textures" / (fields["base_color_texture"] + ".png")) as tex:
            alpha = tex.getpixel((0, 0))[3]
        return fields, alpha

    def test_new_fragment_expressly_opt_in(self):
        new, _ = self.stage()
        old, _ = self.stage(surface="architectural_glass")
        self.assertEqual(new["vice-render-material"], "5")
        self.assertEqual(new["fragment"], "vice_colored_architectural_glass_fs")
        self.assertEqual(old["fragment"], "vice_architectural_glass_fs")
        self.assertEqual(new["base_color"], "1 1 1 0")
        self.assertEqual(new["roughness"], "0.1")

    def test_embedded_alpha_requires_explicit_binding(self):
        rgb = {"base_color": {"image": "test"}}
        mapped, alpha = self.stage(channels=rgb)
        self.assertEqual((mapped["base_color"], alpha), ("1 1 1 0", 255))
        authored, alpha = self.stage(
            channels={**rgb, "alpha": {"image": "test", "component": "A"}},
            base_factor=[0.7, 0.8, 0.9, 0.4]
        )
        self.assertEqual((authored["base_color"], alpha), ("0.7 0.8 0.9 0.4", 53))

    def test_dielectric_rejects_metals_and_keeps_explicit_roughness(self):
        with self.assertRaisesRegex(ValueError, "dielectric"):
            self.stage(metallic=1)
        with self.assertRaisesRegex(ValueError, "dielectric"):
            self.stage(channels={"metallic": {"image": "test", "component": "A"}})
        self.assertEqual(self.stage(roughness=0.83)[0]["roughness"], "0.83")


if __name__ == "__main__":
    unittest.main()
