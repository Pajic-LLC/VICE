"""Deterministic source and summary checks for the planetary-terrain benchmark."""

from __future__ import annotations

import csv
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "scripts"
sys.path.insert(0, str(SCRIPTS))

import generate_planetary_terrain_benchmark as generator  # noqa: E402
import run_planetary_terrain_benchmark as matrix  # noqa: E402


class PlanetaryTerrainBenchmarkTests(unittest.TestCase):
    def test_capture_mode_defaults_to_telemetry_and_opt_in_writes_images(self) -> None:
        timing_args, timing_env = matrix.capture_mode_options(False)
        self.assertEqual(timing_args, ["--timing-only"])
        self.assertEqual(timing_env, {})

        image_args, image_env = matrix.capture_mode_options(True)
        self.assertEqual(image_args, [])
        self.assertEqual(image_env, {"VICE_GAMEPLAY_LINEAR": "1"})

    def test_generated_project_is_deterministic_and_has_expected_receiver_load(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            project = Path(temporary) / "planetary-terrain"
            manifest = generator.generate_project(project)
            self.assertTrue(manifest.is_file())
            world = project / "assets" / "worlds" / "planetary_terrain.vworld"
            source = world.read_text(encoding="ascii")
            first_snapshot = {
                path.relative_to(project): path.read_bytes()
                for path in project.rglob("*") if path.is_file()
            }

            self.assertEqual(
                sum(line.startswith("entity ") for line in source.splitlines()),
                404,
            )
            self.assertEqual(source.count("vehicle 2.5 1.5"), 1)
            self.assertEqual(source.count("resource render_material"), 402)
            self.assertIn("world_clock 0 1000 0 0 1 0", source)
            # Negative X quaternion pitches -Z forward downward toward terrain/props.
            self.assertIn("transform -0.10452846 0 0 0.99452190 1 1 1 camera perspective", source)
            self.assertIn('game_target "planetary-terrain-benchmark"', manifest.read_text())
            copied_shader = project / "assets" / "shaders" / "vice_gpu_pbr_surface.hlsl"
            engine_shader = ROOT / "assets" / "shaders" / "vice_gpu_pbr_surface.hlsl"
            self.assertEqual(copied_shader.read_bytes(), engine_shader.read_bytes())
            materials = sorted((project / "assets" / "materials").glob("*.vmat"))
            self.assertEqual(len(materials), 4)
            for material in materials:
                text = material.read_text(encoding="ascii")
                self.assertIn("vice-render-material 4", text)
                self.assertIn("shaders/vice_gpu_pbr_surface.hlsl", text)

            generator.generate_project(project)
            second_snapshot = {
                path.relative_to(project): path.read_bytes()
                for path in project.rglob("*") if path.is_file()
            }
            self.assertEqual(first_snapshot, second_snapshot)

    def test_percentile_and_frame_csv_summary(self) -> None:
        self.assertAlmostEqual(matrix.percentile([1.0, 2.0, 3.0, 4.0], 0.95), 3.85)
        with tempfile.TemporaryDirectory() as temporary:
            frames = Path(temporary) / "frames.csv"
            with frames.open("w", newline="", encoding="utf-8") as stream:
                writer = csv.DictWriter(stream, fieldnames=[
                    "frame", "gpu_ms", "render_ms", "device_allocated_bytes",
                    "process_peak_rss_bytes", "effective_quality_tier",
                    "ssr_enabled", "ssgi_enabled", "volumetric_clouds",
                ])
                writer.writeheader()
                for index, gpu in enumerate((1.0, 2.0, 3.0, 4.0)):
                    writer.writerow({
                        "frame": index,
                        "gpu_ms": gpu,
                        "render_ms": gpu + 0.5,
                        "device_allocated_bytes": 100 + index,
                        "process_peak_rss_bytes": 1000 + index,
                        "effective_quality_tier": "medium",
                        "ssr_enabled": "1",
                        "ssgi_enabled": "0",
                        "volumetric_clouds": "1",
                    })
            result = matrix.summarize_frames(frames)
            self.assertEqual(result["frames"], 4)
            self.assertEqual(result["effective_tier"], "medium")
            self.assertEqual(result["ssr_enabled"], "1")
            self.assertEqual(result["ssgi_enabled"], "0")
            self.assertEqual(result["volumetric_clouds"], "1")
            self.assertAlmostEqual(result["avg_gpu_ms"], 2.5)
            self.assertAlmostEqual(result["p95_gpu_ms"], 3.85)
            self.assertAlmostEqual(result["p99_gpu_ms"], 3.97)
            self.assertEqual(result["peak_device_memory_bytes"], 103)
            self.assertEqual(result["peak_process_peak_rss_bytes"], 1003)

            # Verify Low tier reports volumetric_clouds == "0" and effective_tier == "low".
            low_frames = Path(temporary) / "low_frames.csv"
            with low_frames.open("w", newline="", encoding="utf-8") as stream:
                writer = csv.DictWriter(stream, fieldnames=[
                    "frame", "gpu_ms", "render_ms", "device_allocated_bytes",
                    "process_peak_rss_bytes", "effective_quality_tier",
                    "ssr_enabled", "ssgi_enabled", "volumetric_clouds",
                ])
                writer.writeheader()
                writer.writerow({
                    "frame": 0, "gpu_ms": 0.9, "render_ms": 1.2,
                    "device_allocated_bytes": 50, "process_peak_rss_bytes": 500,
                    "effective_quality_tier": "low",
                    "ssr_enabled": "0", "ssgi_enabled": "0", "volumetric_clouds": "0",
                })
            low_result = matrix.summarize_frames(low_frames)
            self.assertEqual(low_result["effective_tier"], "low")
            self.assertEqual(low_result["volumetric_clouds"], "0")
            self.assertIn("render_scale", matrix.SUMMARY_FIELDS)

    def test_matrix_has_four_tiers_and_five_effect_variants(self) -> None:
        self.assertEqual(len(matrix.TIERS), 4)
        self.assertEqual(len(matrix.SCENARIOS), 5)
        self.assertEqual(
            [scenario[0] for scenario in matrix.SCENARIOS],
            ["baseline", "ssr", "ssgi", "temporal", "all_on"],
        )


if __name__ == "__main__":
    unittest.main()
