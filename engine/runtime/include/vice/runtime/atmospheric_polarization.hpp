#pragma once

namespace vice::runtime {

// Rayleigh single-scatter degree of linear polarization for scattering cosine
// mu = dot(view, Sun). Mie and multiple scattering are not represented here.
[[nodiscard]] float runtime_rayleigh_polarization_fraction(float scattering_cosine) noexcept;

// Malus-law transmission through a camera polarizer whose axis differs from
// the scattered-light polarization axis by delta radians.
[[nodiscard]] float runtime_polarizer_transmission(
    float polarization_fraction,
    float delta_radians,
    float filter_strength
) noexcept;

} // namespace vice::runtime
