"""Regression for opaque skin staging. Run with Pillow and the checkout's Blender tools."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "blender_export"))
from stage_material import stage


class SkinMappingTests(unittest.TestCase):
    def setUp(self):
        d = tempfile.TemporaryDirectory()
        self.addCleanup(d.cleanup)
        self.root = Path(d.name)
        self.manifest = {"schema": "vice.blender.scene", "version": 1, "materials": {"fixture": {}}, "warnings": []}
        self.mapping = {"id": "00000000-0000-4000-8000-000000000123", "surface": "skin", "uv": "UVMap", "channels": {}}

    def emit(self, **changes):
        (self.root / "scene.vice.json").write_text(json.dumps(self.manifest))
        return stage(self.root, self.root / "assets", "fixture", {**self.mapping, **changes}).read_text()

    def test_routes_opaque_skin_to_skin_shader(self):
        mat = self.emit(roughness=.4, base_factor=[.4,.2,.12,1], metallic=0)
        for field in ("vice-render-material 3", "fragment vice_skin_fs", "vertex vice_surface_vs",
                      "base_color 0.4 0.2 0.12 1", "roughness 0.4", "metallic 0"):
            self.assertIn(field, mat)
        del self.mapping["surface"]
        self.assertIn("fragment vice_gpu_pbr_fs", self.emit())
        self.assertIn("vice-render-material 5", self.emit(surface="blend"))

    def test_rejects_metallic_or_nonopaque_skin(self):
        for invalid in ({"metallic":.3}, {"channels":{"metallic":{}}}, {"channels":{"alpha":{}}},
                        {"base_factor":[1,1,1,.9]}, {"metallic":False}):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                self.emit(**invalid)
        tex=self.root/"sample.png"; Image.new("RGBA",(2,2),(113,91,65,0)).save(tex)
        b=tex.read_bytes(); self.manifest["images"]={"data":{"files":[{"path":tex.name,"bytes":len(b),
            "sha256":hashlib.sha256(b).hexdigest()}],"source":"FILE","color_space":"sRGB"}}
        with self.assertRaisesRegex(ValueError, "contains alpha"):
            self.emit(channels={"base_color":{"image":"data"}})


if __name__ == "__main__":
    unittest.main()
