# 0040 Camera and render mesh poses after simulation

Status — opt-in development API

## Context

A module update precedes the physics step. A camera or panel positioned
there can trail the rendered rigid body by a full step. Velocity prediction
also fails on contact and during rotation.

## Decision

Exporting the marker function `vice_enable_frame_poses_v1` allows a dynamic
module to call `set_camera_pose` and `set_render_mesh_pose` in `on_frame`.
Sample the solved carrier there and publish absolute poses. The normal entity,
thread and transform validation still applies. No simulation controls, lens
changes or other writes are enabled. Older hosts return `wrong_phase`.
No table layout or default callback permission changes.

## Consequences

These are World writes and may be saved in a checkpoint. Reserve the targets
for presentation. Rebuild poses from simulation state, even on a repeated
frame. Frame callbacks have no fixed cadence and may be absent on headless
paths. Keep controls, integration, event handling and audio in fixed updates.
Mounted lights already have a render projection and need no additional write.
