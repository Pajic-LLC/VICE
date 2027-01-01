#pragma once

#include <vice/math/math.hpp>
#include <vice/runtime/astronomy.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace vice::runtime {

enum class SolarSystemPlanet : std::uint8_t {
    mercury = 0U,
    venus = 1U,
    mars = 2U,
    jupiter = 3U,
    saturn = 4U,
};

inline constexpr std::size_t solar_system_planet_count = 5U;

struct RuntimePlanetState {
    SolarSystemPlanet planet = SolarSystemPlanet::mercury;
    // J2000 equatorial unit vector and spherical coordinates.
    math::Vec3 equatorial_direction{1.0F, 0.0F, 0.0F};
    float ra_radians = 0.0F;
    float dec_radians = 0.0F;
    // Local tangent frame direction (+X east, +Y up, +Z south).
    math::Vec3 local_direction{0.0F, 1.0F, 0.0F};
    float altitude_radians = 0.0F;
    // Heliocentric distance r (AU), geocentric distance Delta (AU), phase angle (rad).
    float heliocentric_distance_au = 1.0F;
    float geocentric_distance_au = 1.0F;
    float phase_angle_radians = 0.0F;
    float illuminated_fraction = 1.0F;
    // Apparent visual magnitude V and unit-luminance linear Rec.709 color.
    float apparent_magnitude = 0.0F;
    // Saturn only: Saturnicentric latitude of Earth (ring opening), radians.
    float saturn_ring_tilt_radians = 0.0F;
    math::Vec3 linear_rgb{1.0F, 1.0F, 1.0F};
};

struct RuntimePlanetsFrame {
    std::array<RuntimePlanetState, solar_system_planet_count> planets{};
};

// Evaluates Mercury through Saturn using JPL approximate Keplerian orbital
// elements (Standish, 1800-2050 AD) at the celestial frame's Julian Day and
// transforms them into VICE's local tangent frame.
[[nodiscard]] RuntimePlanetsFrame evaluate_runtime_planets(
    const RuntimeCelestialFrame& celestial
) noexcept;

} // namespace vice::runtime
