"""Static guard for embedded Metal shader sources.

Two Metal-only defects shipped in the planetary terrain shaders and crashed
every macOS capture while Windows (HLSL/D3D12) stayed green:

* vertex inputs declared [[attribute(0..n)]] although the Metal backend binds
  vertex attributes at metal_shader_converter_vertex_attribute_base + location;
* a float4x4 to float3x3 functional cast, which Metal Shading Language rejects.

This test scans every embedded Metal source in the tree so either pattern fails
on every CI platform, including runners without a Metal device.
"""

from __future__ import annotations

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
SOURCE_SUFFIXES = {".cpp", ".hpp", ".h", ".inc", ".mm", ".metal"}
SCAN_ROOTS = ("engine", "apps", "tools")

ATTRIBUTE = re.compile(r"\[\[\s*attribute\(\s*(\d+)\s*\)\s*\]\]")
MATRIX_CAST = re.compile(
    r"\b(?:metal::)?float([234])x([234])\s*\(\s*"
    r"(?:\(?(?:const\s+)?(?:metal::)?float([234])x([234])\)?\s+)?"
    r"([A-Za-z_][A-Za-z0-9_]*(?:(?:\.|->)[A-Za-z_][A-Za-z0-9_]*|\[[^\]\n]*\])*)\s*\)"
)
MATRIX_DECL = re.compile(r"\b(?:metal::)?float([234])x([234])\s+([A-Za-z_][A-Za-z0-9_]*)\b")
ATTRIBUTE_BASE = re.compile(r"metal_shader_converter_vertex_attribute_base\s*=\s*(\d+)")


def source_files() -> list[Path]:
    files: list[Path] = []
    for root in SCAN_ROOTS:
        for path in (ROOT / root).rglob("*"):
            if path.is_file() and path.suffix in SOURCE_SUFFIXES:
                files.append(path)
    return sorted(files)


def metal_attribute_base() -> int:
    text = (ROOT / "engine" / "render" / "src" / "metal" / "rhi.mm").read_text(encoding="utf-8")
    match = ATTRIBUTE_BASE.search(text)
    if match is None:
        raise AssertionError("Could not find metal_shader_converter_vertex_attribute_base in rhi.mm")
    return int(match.group(1))


class MetalShaderSourceContractTests(unittest.TestCase):
    def test_metal_vertex_attributes_use_backend_attribute_base(self) -> None:
        base = metal_attribute_base()
        seen = 0
        problems: list[str] = []
        for path in source_files():
            text = path.read_text(encoding="utf-8", errors="replace")
            if "[[attribute(" not in text:
                continue
            for number, line in enumerate(text.splitlines(), start=1):
                for match in ATTRIBUTE.finditer(line):
                    seen += 1
                    index = int(match.group(1))
                    if index < base:
                        problems.append(f"{path.relative_to(ROOT)}:{number}: attribute({index}) is below base {base}")
        self.assertGreater(seen, 0, "No Metal vertex attributes found; scan roots may be wrong")
        self.assertEqual(problems, [])

    def test_planetary_terrain_metal_inputs_match_layout_locations(self) -> None:
        base = metal_attribute_base()
        layout = (ROOT / "engine" / "runtime" / "src" / "planetary_terrain_gpu.cpp").read_text(encoding="utf-8")
        locations = {
            name: int(location)
            for name, location in re.findall(
                r'\{"(POSITION|NORMAL|TEXCOORD)",\s*0U,\s*(\d+)U', layout
            )
        }
        self.assertEqual(set(locations), {"POSITION", "NORMAL", "TEXCOORD"})
        source = (ROOT / "engine" / "runtime" / "src" / "planetary_terrain_renderer.cpp").read_text(encoding="utf-8")
        for struct in ("PlanetaryTerrainVertexIn", "PlanetaryTerrainMotionVertexIn"):
            bodies = [
                match.group(1)
                for match in re.finditer(r"struct\s+" + struct + r"\s*\{(.*?)\};", source, re.S)
                if "[[attribute(" in match.group(1)
            ]
            self.assertEqual(len(bodies), 1, struct)
            body_text = bodies[0]
            found = {
                field: int(index)
                for field, index in re.findall(
                    r"\b(position|normal|uv)\s*\[\[attribute\((\d+)\)\]\]", body_text
                )
            }
            expected = {
                "position": base + locations["POSITION"],
                "normal": base + locations["NORMAL"],
                "uv": base + locations["TEXCOORD"],
            }
            self.assertEqual(found, expected, struct)

    def test_metal_sources_do_not_cast_between_matrix_sizes(self) -> None:
        problems: list[str] = []
        for path in source_files():
            text = path.read_text(encoding="utf-8", errors="replace")
            if "metal_stdlib" not in text and path.suffix != ".metal":
                continue
            declared: dict[str, tuple[str, str]] = {}
            for match in MATRIX_DECL.finditer(text):
                declared[match.group(3)] = (match.group(1), match.group(2))
            for number, line in enumerate(text.splitlines(), start=1):
                for match in MATRIX_CAST.finditer(line):
                    target = (match.group(1), match.group(2))
                    if match.group(3) is not None:
                        source_size = (match.group(3), match.group(4))
                    else:
                        expression = match.group(5)
                        member = re.split(r"\.|->", expression)[-1]
                        member = member.split("[", 1)[0]
                        source_size = declared.get(expression, declared.get(member))
                    if source_size is not None and source_size != target:
                        problems.append(
                            f"{path.relative_to(ROOT)}:{number}: float{target[0]}x{target[1]}"
                            f" constructed from float{source_size[0]}x{source_size[1]}"
                        )
        self.assertEqual(problems, [])


if __name__ == "__main__":
    unittest.main()
