# Standard player controls and camera

VICE game modules can share the standard gameplay control policy in
`vice/runtime/standard_gameplay_controls.hpp` and
`vice/runtime/standard_gameplay_camera.hpp`. This is the established
CRASHOUT-style baseline, not a new native device reader or a second physics
controller. The module observes one accepted gamepad snapshot through the
host, then supplies the game-specific semantic ownership and authored actor,
camera and vehicle roles.

- `shape_stick` applies a radial 0.16 deadzone; `shape_trigger` applies 0.045.
  `camera_relative` converts shaped screen-relative demand into the world
  plane. A held direction stays world-stable while the camera orbits; deliberate
  resteering reacquires its basis.
- `walk_speed` and `ground_velocity_command` operate on measured
  support-relative velocity with bounded original acceleration and reversal
  (1.28/2.43/4.10 nominal walk/jog/sprint). Species-specific animation,
  jumps, sprint permissions and other actions remain game policy.
- `CameraController` retains the authorized initial camera lens/distance,
  follows actual motion, damps orbit/shoulder/recenter, and casts collision rays
  through the host. View cycles standard, wide, close and first person.
  First-person anchors are authored by the consumer; the module requests
  local presentation through the existing SDK. Inspect and FOV adjustment
  are optional chase-camera controls and do not override modal ownership.
- `Handling` maps owned throttle/brake/steering intent, based on measured
  chassis telemetry. It does not directly set a chassis pose or replace
  VICE's vehicle solver. Reverse requires an actual low-speed transition.
- Game modules arbitrate context-specific buttons and modal UI before calling
  the policy. Invalid/stale state and focus loss must not generate movement,
  camera switches, interactions or observations. Failed host lens writes
  cannot count as applied.

The host controls physics, raycasts, input snapshot validity and actual camera
writes. These policies do not assert asset, game-specific role, native input
device, renderer or packaging qualification; each consumer must test those
using its actual scene.
