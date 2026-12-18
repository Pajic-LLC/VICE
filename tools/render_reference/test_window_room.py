import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from PIL import Image

from window_room_fixture import create
from stage_material import stage


class WindowRoomTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.bundle = self.root / "source"
        self.bundle.mkdir()
        self.doc = {"schema": "vice.blender.scene", "version": 1, "materials": {"test": {}}, "warnings": []}
        (self.bundle / "scene.vice.json").write_text(json.dumps(self.doc), encoding="utf-8")
        self.mapping = {"id": "00000000-0000-4000-8000-000000000123", "uv": "UVMap", "channels": {},
                        "surface": "window_room", "room_depth_ratio": 1.25, "room_seed": 1234}

    def stage(self, values):
        return stage(self.bundle, self.root / "assets", "test", values).read_text()

    def test_room_selects_only_opt_in_forward_entry(self):
        room = self.stage(self.mapping)
        self.assertIn("vice-render-material 5", room)
        self.assertIn("fragment vice_window_room_fs", room)
        self.assertIn("window_room_depth_ratio 1.25", room)
        self.assertIn("window_room_seed 1234", room)
        legacy = self.stage({key: value for key, value in {**self.mapping, "surface": "architectural_glass"}.items()
                             if not key.startswith("room_")})
        self.assertIn("fragment vice_architectural_glass_fs", legacy)
        self.assertNotIn("window_room_", legacy)
        self.assertIn("base_color 1 1 1 0", legacy)

    def test_plain_glass_keeps_explicit_absorption_and_non_glass_defaults(self):
        glass = {"id": self.mapping["id"], "uv": "UVMap", "channels": {}, "surface": "architectural_glass"}
        for v in (0, .03, .37, 1):
            self.assertIn(f"base_color 1 1 1 {v}\n", self.stage({**glass, "base_factor": [1, 1, 1, v]}))
        for mode in ("opaque", "blend"):
            self.assertIn("base_color 1 1 1 1\n", self.stage({**glass, "surface": mode}))
        path = self.bundle / "alpha.png"
        Image.new("RGBA", (1, 1), (128, 140, 160, 77)).save(path)
        data = path.read_bytes()
        self.doc["images"] = {"tex": {
            "files": [{"path": path.name, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}],
            "source": "FILE", "color_space": "sRGB",
        }}
        (self.bundle / "scene.vice.json").write_text(json.dumps(self.doc), encoding="utf-8")
        for channels in ({"base_color": {"image": "tex"}}, {"alpha": {"image": "tex", "component": "A"}}):
            self.assertIn("base_color 1 1 1 1\n", self.stage({**glass, "channels": channels}))

    def test_room_requires_well_formed_metadata_and_dielectric(self):
        for invalid in ({"room_seed": -1}, {"room_seed": True}, {"room_seed": 65536},
                        {"room_seed": .5}, {"room_depth_ratio": .2}, {"room_depth_ratio": 4.1},
                        {"room_depth_ratio": float("nan")}, {"metallic": 0},
                        {"surface": "architectural_glass"}):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                self.stage({**self.mapping, **invalid})
        with self.assertRaises(ValueError):
            self.stage({key: value for key, value in self.mapping.items() if key != "room_seed"})

    def test_room_panorama_validation(self):
        for size in ((16, 8), (16, 16)):
            path = self.bundle / "pano.png"
            Image.new("RGB", size, (180, 155, 145)).save(path)
            data = path.read_bytes()
            self.doc["images"] = {"pano": {
                "files": [{"path": "pano.png", "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}],
                "source": "FILE", "color_space": "sRGB",
            }}
            (self.bundle / "scene.vice.json").write_text(json.dumps(self.doc), encoding="utf-8")
            mapping = {**self.mapping, "channels": {"emissive": {"image": "pano"}}}
            if size[0] == 2 * size[1]:
                self.assertIn("fragment vice_window_room_fs", self.stage(mapping))
            else:
                with self.assertRaisesRegex(ValueError, "2:1"):
                    self.stage(mapping)

    def test_two_skies_use_same_deterministic_materials_and_real_glass_control(self):
        paths = [self.root / "day", self.root / "night", self.root / "second-night"]
        for path, sky in zip(paths, ("day", "night", "night")):
            create(path, sky)
        def materials(path):
            return {f.name: f.read_bytes() for f in (path / "assets/materials").glob("*.vmat")}
        self.assertEqual(materials(paths[0]), materials(paths[1]))
        self.assertEqual(materials(paths[1]), materials(paths[2]))
        kinds = [entry["kind"] for entry in json.loads((paths[0] / "scene.json").read_text())["materials"].values()]
        self.assertEqual(kinds.count("window_room"), 2)
        self.assertEqual(kinds.count("glass"), 1)
        self.assertNotEqual((paths[0] / "assets/environment/sky.hdr").read_bytes(),
                            (paths[1] / "assets/environment/sky.hdr").read_bytes())


if __name__ == "__main__":
    unittest.main()
