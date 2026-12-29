# Native presentation and scene resolution

Metal and Direct3D 12 retain the real native drawable/back-buffer dimensions.
The runtime can cap the scene independently via `ApplicationConfig::render_resolution`
or the standalone player's `VICE_GAMEPLAY_RENDER_RESOLUTION=720p|1080p|native`.
Explicit development sessions and `VICE_RUNTIME_HUD=1` previews default to
1080p. Unmodified ordinary player and embedded host launches remain Native.

720p and 1080p are maximum scene pixel boxes (1280 × 720 and 1920 × 1080), not
window sizes, quality presets or display mode requests. Fit the drawable
aspect inside the box, round one scene dimension to the nearest pixel, and
never supersample a smaller window. For example, a 3840 × 2160 native
fullscreen uses actual 1920 × 1080 scene targets at 1080p (25% of its native
scene pixels). A 2560 × 1600 output uses 1728 × 1080. The perspective uses the
exact native aspect; every scene-space pass uses the actual internal pixel
extent. When the scene extent already matches the native output, tone-map sampling
fills the drawable directly. When dynamic resolution or a scene pixel budget
makes the scene smaller than the output, the vendor-neutral upscaler writes a
presentation HDR target first. Apple devices use MetalFX spatial scaling by
default. `VICE_UPSCALER=temporal` opts into MetalFX temporal scaling when it is
available. Other devices use bilinear upscaling.

Resize or preset changes that alter internal dimensions recreate size-dependent
scene/depth/motion/bloom resources and invalidate their temporal/Hi-Z history.
AO, GI and reflections receive the same scene dimensions and use their existing
resize paths. Shadow maps, resource budgets and all other review-profile
settings are unchanged. Logical window dimensions, backing scale, input events
and native developer HUD remain in output coordinates. The optional runtime
trace retains its existing native width/height columns and appends actual raw
scene width/height and selected preset.
