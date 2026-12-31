import csv
import json
import tempfile
import unittest
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sweep_environment_lighting as sweep


class SweepEnvironmentLightingTests(unittest.TestCase):
    def test_dry_run_matrix_generation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "grid"
            args = sweep.parse_args(
                [
                    "--renderer", "/fake/vice_render_reference",
                    "--project", "/fake/project.viceproj",
                    "--cache", "/fake/cache",
                    "--output", str(out_dir),
                    "--times", "2026-06-21T02:00:00Z", "2026-06-21T12:00:00Z",
                    "--weathers", "clear", "doomsday",
                    "--moon-phases", "0.0", "0.5",
                    "--dry-run",
                ]
            )
            rows = sweep.run_sweep(args)
            self.assertEqual(len(rows), 8)
            self.assertTrue((out_dir / "sweep_summary.csv").is_file())
            self.assertTrue((out_dir / "sweep_summary.json").is_file())

            with (out_dir / "sweep_summary.csv").open(encoding="utf-8") as fh:
                csv_rows = list(csv.DictReader(fh))
            self.assertEqual(len(csv_rows), 8)
            self.assertEqual(csv_rows[0]["weather"], "clear")

            data = json.loads((out_dir / "sweep_summary.json").read_text(encoding="utf-8"))
            self.assertEqual(len(data["cases"]), 8)

    def test_case_env_variables(self) -> None:
        env = sweep.build_case_env(
            {},
            {"utc": "2026-06-21T02:00:00Z", "weather": "storm", "moon_phase": 0.5},
            "high",
        )
        self.assertEqual(env["VICE_DEBUG_TIME_UTC"], "2026-06-21T02:00:00Z")
        self.assertEqual(env["VICE_DEBUG_TIME_PAUSED"], "1")
        self.assertEqual(env["VICE_DEBUG_WEATHER"], "storm")
        self.assertEqual(env["VICE_DEBUG_MOON_PHASE"], "0.5")
        self.assertEqual(env["VICE_GAMEPLAY_QUALITY_TIER"], "high")


if __name__ == "__main__":
    unittest.main()
