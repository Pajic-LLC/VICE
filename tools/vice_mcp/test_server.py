import json
import unittest
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import server


class ViceMcpServerTests(unittest.TestCase):
    def test_initialize_and_tools_list(self) -> None:
        init = server.handle_request({"jsonrpc": "2.0", "id": 1, "method": "initialize"})
        assert init is not None
        self.assertEqual(init["result"]["serverInfo"]["name"], "vice-env-mcp")

        listed = server.handle_request({"jsonrpc": "2.0", "id": 2, "method": "tools/list"})
        assert listed is not None
        names = {t["name"] for t in listed["result"]["tools"]}
        self.assertIn("vice_env_status", names)
        self.assertIn("vice_env_set_time", names)
        self.assertIn("vice_env_weather", names)
        self.assertIn("vice_env_eval", names)

    def test_cli_arg_mapping(self) -> None:
        self.assertEqual(
            server.build_cli_args("vice_env_set_time", {"session": "/tmp/s", "utc": "2026-06-21T02:00:00Z"}),
            ["runtime", "env", "/tmp/s", "set-time", "2026-06-21T02:00:00Z"],
        )
        self.assertEqual(
            server.build_cli_args("vice_env_moon", {"session": "/tmp/s", "phase": 0.5, "elevation": 35, "azimuth": 180}),
            ["runtime", "env", "/tmp/s", "moon", "0.5", "35", "180"],
        )
        self.assertEqual(
            server.build_cli_args("vice_env_weather", {"session": "/tmp/s", "preset": "doomsday", "blend_seconds": 5}),
            ["runtime", "env", "/tmp/s", "weather", "doomsday", "--blend", "5"],
        )
        self.assertEqual(
            server.build_cli_args("vice_env_eval", {"lat": 25.76, "lon": -80.19, "utc": "02:00:00", "weather": "overcast"}),
            ["runtime", "env-eval", "--lat", "25.76", "--lon", "-80.19", "--utc", "02:00:00", "--weather", "overcast"],
        )

    def test_tools_call_dispatch(self) -> None:
        captured: list[list[str]] = []

        def fake_runner(args: list[str]) -> tuple[str, int]:
            captured.append(args)
            return json.dumps({"schema": "vice.dev.v1", "ok": True}), 0

        resp = server.handle_request(
            {
                "jsonrpc": "2.0",
                "id": 3,
                "method": "tools/call",
                "params": {"name": "vice_env_scale", "arguments": {"session": "/tmp/s", "multiplier": 600}},
            },
            cli_runner=fake_runner,
        )
        assert resp is not None
        self.assertFalse(resp["result"]["isError"])
        self.assertEqual(captured, [["runtime", "env", "/tmp/s", "scale", "600"]])


    def test_weather_sim_and_eval_knobs(self) -> None:
        self.assertEqual(
            server.build_cli_args("vice_env_weather_sim", {"session": "/tmp/s", "seed": 42, "coastal": 0.85}),
            ["runtime", "env", "/tmp/s", "weather-sim", "--seed", "42", "--coastal", "0.85"],
        )
        self.assertEqual(
            server.build_cli_args("vice_env_weather_sim", {"session": "/tmp/s", "auto": True}),
            ["runtime", "env", "/tmp/s", "weather-sim", "auto"],
        )
        self.assertEqual(
            server.build_cli_args("vice_env_eval", {"lat": 25.77, "lon": -80.19, "seed": 42, "coastal": 0.85}),
            ["runtime", "env-eval", "--lat", "25.77", "--lon", "-80.19", "--seed", "42", "--coastal", "0.85"],
        )


    def test_bloom_and_ibl_scale(self) -> None:
        self.assertEqual(server.build_cli_args("vice_env_bloom", {"session": "/tmp/s", "enabled": False}),
                         ["runtime", "env", "/tmp/s", "bloom", "off"])
        self.assertEqual(server.build_cli_args("vice_env_bloom", {"session": "/tmp/s", "enabled": True}),
                         ["runtime", "env", "/tmp/s", "bloom", "on"])
        self.assertEqual(server.build_cli_args("vice_env_ibl_scale", {"session": "/tmp/s", "scale": 0}),
                         ["runtime", "env", "/tmp/s", "ibl-scale", "0"])
        self.assertEqual(server.build_cli_args("vice_env_ibl_scale", {"session": "/tmp/s", "auto": True}),
                         ["runtime", "env", "/tmp/s", "ibl-scale", "auto"])

if __name__ == "__main__":
    unittest.main()
