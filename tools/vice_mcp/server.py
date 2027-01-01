#!/usr/bin/env python3
"""Minimal zero-dependency MCP stdio server for VICE engine environment debug controls.

Delegates directly to the typed `vice` CLI (`vice.dev.v1` envelope) so humans,
CLI scripts, and AI agents share exact parity and token-efficient structured JSON.
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
from typing import Any


def resolve_vice_cli() -> str:
    explicit = os.environ.get("VICE_CLI_PATH")
    if explicit:
        return explicit
    found = shutil.which("vice")
    return found or "vice"


TOOLS: list[dict[str, Any]] = [
    {
        "name": "vice_env_status",
        "description": "Read current time-of-day, sun, moon, and weather debug state from a live VICE dev session.",
        "inputSchema": {
            "type": "object",
            "properties": {"session": {"type": "string", "description": "Runtime dev session directory path."}},
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_pause",
        "description": "Pause or resume the environment debug clock in a live VICE dev session.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "paused": {"type": "boolean"},
            },
            "required": ["session", "paused"],
        },
    },
    {
        "name": "vice_env_scale",
        "description": "Set environment time multiplier (e.g. 1, 60, 600, 3600) in a live VICE dev session.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "multiplier": {"type": "number"},
            },
            "required": ["session", "multiplier"],
        },
    },
    {
        "name": "vice_env_cycle_24h",
        "description": "Auto-cycle a full 24-hour day in N wall seconds (0 disables).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "seconds": {"type": "number"},
            },
            "required": ["session", "seconds"],
        },
    },
    {
        "name": "vice_env_set_time",
        "description": "Set absolute UTC date/time (ISO-8601) or time-of-day (HH:MM[:SS] or decimal hours).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "utc": {"type": "string"},
            },
            "required": ["session", "utc"],
        },
    },
    {
        "name": "vice_env_step",
        "description": "Step environment time forward or backward by delta seconds.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "seconds": {"type": "number"},
            },
            "required": ["session", "seconds"],
        },
    },
    {
        "name": "vice_env_sun",
        "description": "Override sun elevation/azimuth degrees or restore automatic ephemeris (auto=true).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "auto": {"type": "boolean"},
                "elevation": {"type": "number"},
                "azimuth": {"type": "number"},
            },
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_moon",
        "description": "Override moon phase [0,1) and optional elevation/azimuth, or restore automatic ephemeris (auto=true).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "auto": {"type": "boolean"},
                "phase": {"type": "number"},
                "elevation": {"type": "number"},
                "azimuth": {"type": "number"},
            },
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_weather",
        "description": "Set weather preset (clear|partly_cloudy|overcast|storm|doomsday) with optional blend seconds, or auto=true.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "auto": {"type": "boolean"},
                "preset": {"type": "string"},
                "blend_seconds": {"type": "number"},
            },
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_weather_params",
        "description": "Directly override weather parameters (coverage, density, precip, turbidity, wind_x, wind_z).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "coverage": {"type": "number"},
                "density": {"type": "number"},
                "precip": {"type": "number"},
                "turbidity": {"type": "number"},
                "wind_x": {"type": "number"},
                "wind_z": {"type": "number"},
            },
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_weather_cycle",
        "description": "Continuously blend through weather presets over period_seconds (0 disables).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "period_seconds": {"type": "number"},
            },
            "required": ["session", "period_seconds"],
        },
    },
    {
        "name": "vice_env_weather_sim",
        "description": "Configure the deterministic engine weather simulation (seed, coastal factor in [0, 1] or 'auto', or auto=true to reset).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "auto": {"type": "boolean"},
                "seed": {"type": ["integer", "string"]},
                "coastal": {"type": ["number", "string"]},
            },
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_camera",
        "description": "Aim the capture camera by yaw and pitch in degrees (yaw = compass azimuth, 0 north, 180 south; pitch = elevation, positive up), or auto=true to release it. Does not change time or weather.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "yaw": {"type": "number"},
                "pitch": {"type": "number"},
                "auto": {"type": "boolean"},
            },
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_bloom",
        "description": "Enable or disable bloom in gameplay captures to isolate highlight sources. Does not change time or weather.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "enabled": {"type": "boolean"},
            },
            "required": ["session", "enabled"],
        },
    },
    {
        "name": "vice_env_ibl_scale",
        "description": "Scale sky image-based lighting and sky specular on surfaces (0 disables it, 1 is normal, max 16), or auto=true to restore 1. Does not change time or weather.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "session": {"type": "string"},
                "scale": {"type": "number", "minimum": 0, "maximum": 16},
                "auto": {"type": "boolean"},
            },
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_reset",
        "description": "Reset all environment debug overrides back to simulation defaults.",
        "inputSchema": {
            "type": "object",
            "properties": {"session": {"type": "string"}},
            "required": ["session"],
        },
    },
    {
        "name": "vice_env_eval",
        "description": "Evaluate deterministic sun, moon, and weather state offline without a running player.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "lat": {"type": "number"},
                "lon": {"type": "number"},
                "utc": {"type": "string"},
                "step": {"type": "number"},
                "sun_elevation": {"type": "number"},
                "sun_azimuth": {"type": "number"},
                "moon_phase": {"type": "number"},
                "moon_elevation": {"type": "number"},
                "moon_azimuth": {"type": "number"},
                "weather": {"type": "string"},
                "coverage": {"type": "number"},
                "turbidity": {"type": "number"},
                "seed": {"type": ["integer", "string"]},
                "coastal": {"type": ["number", "string"]},
            },
        },
    },
]


def build_cli_args(tool_name: str, args: dict[str, Any]) -> list[str]:
    if tool_name == "vice_env_eval":
        cmd = ["runtime", "env-eval"]
        if "lat" in args:
            cmd += ["--lat", str(args["lat"])]
        if "lon" in args:
            cmd += ["--lon", str(args["lon"])]
        if "utc" in args:
            cmd += ["--utc", str(args["utc"])]
        if "step" in args:
            cmd += ["--step", str(args["step"])]
        if "sun_elevation" in args and "sun_azimuth" in args:
            cmd += ["--sun", str(args["sun_elevation"]), str(args["sun_azimuth"])]
        if "moon_phase" in args:
            cmd += ["--moon-phase", str(args["moon_phase"])]
        if "moon_elevation" in args and "moon_azimuth" in args:
            cmd += ["--moon", str(args["moon_elevation"]), str(args["moon_azimuth"])]
        if "weather" in args:
            cmd += ["--weather", str(args["weather"])]
        if "coverage" in args:
            cmd += ["--coverage", str(args["coverage"])]
        if "turbidity" in args:
            cmd += ["--turbidity", str(args["turbidity"])]
        if "seed" in args:
            cmd += ["--seed", str(args["seed"])]
        if "coastal" in args:
            cmd += ["--coastal", str(args["coastal"])]
        return cmd

    session = str(args["session"])
    base = ["runtime", "env", session]
    if tool_name == "vice_env_status":
        return base + ["status"]
    if tool_name == "vice_env_reset":
        return base + ["reset"]
    if tool_name == "vice_env_pause":
        return base + (["pause"] if args.get("paused") else ["resume"])
    if tool_name == "vice_env_scale":
        return base + ["scale", str(args["multiplier"])]
    if tool_name == "vice_env_cycle_24h":
        return base + ["cycle-24h", str(args["seconds"])]
    if tool_name == "vice_env_set_time":
        return base + ["set-time", str(args["utc"])]
    if tool_name == "vice_env_step":
        return base + ["step", str(args["seconds"])]
    if tool_name == "vice_env_sun":
        if args.get("auto"):
            return base + ["sun", "auto"]
        return base + ["sun", str(args["elevation"]), str(args["azimuth"])]
    if tool_name == "vice_env_moon":
        if args.get("auto"):
            return base + ["moon", "auto"]
        cmd = base + ["moon", str(args["phase"])]
        if "elevation" in args and "azimuth" in args:
            cmd += [str(args["elevation"]), str(args["azimuth"])]
        return cmd
    if tool_name == "vice_env_weather":
        if args.get("auto"):
            return base + ["weather", "auto"]
        cmd = base + ["weather", str(args["preset"])]
        if "blend_seconds" in args and float(args["blend_seconds"]) > 0.0:
            cmd += ["--blend", str(args["blend_seconds"])]
        return cmd
    if tool_name == "vice_env_weather_params":
        cmd = base + ["weather-params"]
        for key, flag in [
            ("coverage", "--coverage"),
            ("density", "--density"),
            ("precip", "--precip"),
            ("turbidity", "--turbidity"),
            ("wind_x", "--wind-x"),
            ("wind_z", "--wind-z"),
        ]:
            if key in args:
                cmd += [flag, str(args[key])]
        return cmd
    if tool_name == "vice_env_camera":
        if args.get("auto"):
            return base + ["camera", "auto"]
        return base + ["camera", str(args["yaw"]), str(args["pitch"])]
    if tool_name == "vice_env_bloom":
        enabled = args.get("enabled")
        if not isinstance(enabled, bool):
            raise ValueError("vice_env_bloom requires enabled true or false")
        return base + ["bloom", "on" if enabled else "off"]
    if tool_name == "vice_env_ibl_scale":
        if args.get("auto"):
            return base + ["ibl-scale", "auto"]
        return base + ["ibl-scale", str(args["scale"])]
    if tool_name == "vice_env_weather_cycle":
        return base + ["weather-cycle", str(args["period_seconds"])]
    if tool_name == "vice_env_weather_sim":
        if args.get("auto"):
            return base + ["weather-sim", "auto"]
        cmd = base + ["weather-sim"]
        if "seed" in args:
            cmd += ["--seed", str(args["seed"])]
        if "coastal" in args:
            cmd += ["--coastal", str(args["coastal"])]
        return cmd
    raise ValueError(f"Unknown tool: {tool_name}")


def handle_request(request: dict[str, Any], cli_runner=None) -> dict[str, Any] | None:
    method = request.get("method")
    req_id = request.get("id")
    if method == "notifications/initialized":
        return None
    if method == "initialize":
        return {
            "jsonrpc": "2.0",
            "id": req_id,
            "result": {
                "protocolVersion": "2024-11-05",
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "vice-env-mcp", "version": "1.0.0"},
            },
        }
    if method == "tools/list":
        return {"jsonrpc": "2.0", "id": req_id, "result": {"tools": TOOLS}}
    if method == "tools/call":
        params = request.get("params") or {}
        tool_name = params.get("name", "")
        arguments = params.get("arguments") or {}
        try:
            cli_args = build_cli_args(tool_name, arguments)
            if cli_runner is not None:
                stdout, returncode = cli_runner(cli_args)
            else:
                proc = subprocess.run(
                    [resolve_vice_cli(), *cli_args],
                    capture_output=True,
                    text=True,
                    check=False,
                )
                stdout = proc.stdout.strip() or proc.stderr.strip()
                returncode = proc.returncode
            return {
                "jsonrpc": "2.0",
                "id": req_id,
                "result": {
                    "content": [{"type": "text", "text": stdout}],
                    "isError": returncode != 0,
                },
            }
        except Exception as exc:
            return {
                "jsonrpc": "2.0",
                "id": req_id,
                "result": {
                    "content": [{"type": "text", "text": json.dumps({"ok": False, "error": str(exc)})}],
                    "isError": True,
                },
            }
    return {
        "jsonrpc": "2.0",
        "id": req_id,
        "error": {"code": -32601, "message": f"Method not found: {method}"},
    }


def main() -> int:
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        request = json.loads(line)
        response = handle_request(request)
        if response is not None:
            sys.stdout.write(json.dumps(response) + "\n")
            sys.stdout.flush()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
