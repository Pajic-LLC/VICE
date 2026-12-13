"""Verify shared static geometry and world placement in the glTF reference cook."""

from base64 import b64encode
import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest

from external_assets import stage
from scenes import uid


class StaticGltfInstancesTest(unittest.TestCase):
    def test_translated_nodes_share_geometry_and_preserve_world_bounds(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            payload = struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 1, 0)
            source = root / "triangle.gltf"
            source.write_text(json.dumps({
                "asset": {"version": "2.0"},
                "buffers": [{"byteLength": len(payload),
                             "uri": "data:application/octet-stream;base64," + b64encode(payload).decode()}],
                "bufferViews": [{"buffer": 0, "byteLength": len(payload)}],
                "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"}],
                "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
                "nodes": [{"mesh": 0}, {"mesh": 0, "translation": [2, 0, 0]},
                          {"mesh": 0, "translation": [4, 0, 0], "scale": [-1, 1, 1]}],
                "scenes": [{"nodes": [0, 1, 2]}],
            }))

            staged = root / "staged"
            fixture = stage(source, staged, "instance test", unit_scale=2)
            report = json.loads((staged / "admission.json").read_text())
            self.assertEqual(report["bounds"], [[0, 0, 0], [8, 2, 0]])
            self.assertEqual(report["placed_triangles"], 3)
            self.assertEqual(report["unique_triangles"], 2)
            self.assertEqual(report["mesh_resources"], 2)
            self.assertEqual(len(list((fixture.assets / "meshes").glob("*.vmesh"))), 2)

            world = (fixture.assets / "worlds/scene.vworld").read_text()
            mesh = uid("mesh/node0_prim0_0")
            self.assertEqual(world.count(f"resource {mesh}\n"), 1)
            self.assertIn(f"spatial 0 0 0 1 resource render_mesh {mesh}", world)
            self.assertIn(f"spatial 4 0 0 1 resource render_mesh {mesh}", world)
            self.assertIn(f"spatial 8 0 0 1 resource render_mesh {uid('mesh/node2_prim0_0')}", world)


if __name__ == "__main__":
    unittest.main()
