#pragma once

// Physical emissive luminance contract (ADR 0060).
//
// Material emissive (emissive_color * emissive_intensity * emissive texture)
// is scene-linear radiance in the engine's legacy unitless scale. This header
// gives that scale a physical meaning in nits (cd/m^2) so games can author
// emissive surfaces from real-world luminance.
//
// The renderer is not changed by this header: it documents the mapping and
// provides conversions for authoring tools and game code.

namespace vice::runtime {

// Compatibility scale for legacy unitless emissive values.
// 1.0 legacy scene-linear emissive == 250 nits.
// Chosen so the legacy Bay Run window emissives (0.41-0.68) land at about
// 100-170 nits, inside the range of a lit office window seen from outside
// at night (about 50-300 nits).
inline constexpr float emissive_nits_per_legacy_unit = 250.0F;

// Typical emitted luminance, in nits.
inline constexpr float emissive_nits_candle_flame = 10000.0F;
inline constexpr float emissive_nits_lit_office_window_min = 50.0F;
inline constexpr float emissive_nits_lit_office_window_max = 300.0F;
inline constexpr float emissive_nits_phone_screen = 500.0F;
inline constexpr float emissive_nits_car_taillight_min = 1000.0F;
inline constexpr float emissive_nits_car_taillight_max = 5000.0F;
inline constexpr float emissive_nits_streetlamp_lens_min = 10000.0F;
inline constexpr float emissive_nits_overcast_sky = 2000.0F;
inline constexpr float emissive_nits_clear_day_sky = 8000.0F;

// Converts a physical luminance in nits to the legacy scene-linear emissive
// value written into a material's emissive_intensity (with emissive_color
// carrying the chromaticity, max channel 1).
[[nodiscard]] constexpr float emissive_legacy_from_nits(const float nits) noexcept {
    return nits / emissive_nits_per_legacy_unit;
}

// Converts a legacy unitless scene-linear emissive value to nits.
[[nodiscard]] constexpr float emissive_nits_from_legacy(const float legacy) noexcept {
    return legacy * emissive_nits_per_legacy_unit;
}

} // namespace vice::runtime
