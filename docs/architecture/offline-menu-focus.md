# Offline menu focus

The standalone cooked-world player owns the local simulation. It explicitly sets
`ApplicationConfig::session_authority` to `offline_local`. Other embedding hosts
default to `unknown`, and hosts for networked sessions must use `networked`.
Neither mode grants local menus authority to slow or blur the world. A persistent
record, save, environment variable or client connection heuristic does not select the mode.

A module with a held menu can request the optional ABI-1 `module::Frame` tail:
check `frame.size >= offsetof(Frame, background_blur_pixels) + sizeof(float)`
and `frame.offline_focus_available == 1` before setting `offline_focus_held = 1`
and `background_blur_pixels`. The request is renewed each frame. Legacy SDKs
and legacy modules remain usable without the effect. The renderer clamps
nonfinite radii to zero; finite values are clamped between zero and six pixels.
Only the rendered scene is softened. OS HUD overlays stay sharp.

Under a held offline request, one of four real fixed clock ticks advances the
original 1/120-second authored solver step; skipped wall ticks are not banked.
World, gameplay and animated rigs follow simulated time. The audio mixer, source
playheads and input events follow real time. Variable-step projects get the
same 0.25 rate without changing their loop. Release, world-window focus loss
and module stop restore normal behavior; alternate game input implementations
must clear the held request on cancel or device disconnection.

Regression suites: `vice_runtime_tests` (module and host compatibility),
`vice_runtime_gameplay_tests` (actual authored solver displacement and return
to normal), and `vice_presentation_tests` (independent audio and animation).
