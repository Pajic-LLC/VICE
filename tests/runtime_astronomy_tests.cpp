#include <vice/runtime/astronomy.hpp>
#include <vice/world/clock.hpp>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

#define CHECK(c) do { if (!(c)) { std::cerr << "Failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice;
    constexpr double pi = 3.14159265358979323846;
    const runtime::RuntimeAstronomySettings equator_noon{};
    const auto noon = runtime::evaluate_runtime_celestial_frame(0U, equator_noon);
    CHECK(std::abs(noon.julian_day - 2'460'677.0) < 1e-6);
    CHECK(noon.sun_direction.y > 0.85F);
    CHECK(noon.sun_altitude_radians > 1.0F);
    CHECK(noon.star_visibility == 0.0F);
    CHECK(noon.moon_illumination >= 0.0F && noon.moon_illumination <= 1.0F);
    CHECK(noon.moon_angular_radius_radians > 0.003F &&
          noon.moon_angular_radius_radians < 0.006F);

    const auto midnight = runtime::evaluate_runtime_celestial_frame(
        43'200U * world::world_ticks_per_second, equator_noon
    );
    CHECK(midnight.sun_altitude_radians < -1.0F);
    CHECK(midnight.star_visibility > 0.99F);

    const auto high_altitude = runtime::evaluate_runtime_celestial_frame(
        0U, equator_noon, 100'000.0F
    );
    CHECK(high_altitude.star_visibility > 0.999F);
    const auto cruise_altitude = runtime::evaluate_runtime_celestial_frame(
        0U, equator_noon, 12'000.0F
    );
    CHECK(cruise_altitude.star_visibility < 0.001F);
    const auto half_day = runtime::evaluate_runtime_celestial_frame(
        43'200U * world::world_ticks_per_second, equator_noon
    );
    CHECK(std::abs(half_day.moon_direction.y - noon.moon_direction.y) > 0.25F);

    const runtime::RuntimeAstronomySettings miami{
        .epoch_unix_seconds = equator_noon.epoch_unix_seconds + 5.0 * 60.0 * 60.0,
        .observer_latitude_degrees = 25.7617,
        .observer_longitude_degrees = -80.1918,
    };
    const auto miami_frame = runtime::evaluate_runtime_celestial_frame(0U, miami);
    CHECK(miami_frame.sin_latitude > 0.4F && miami_frame.sin_latitude < 0.5F);
    CHECK(miami_frame.sun_direction.y > 0.0F);
    auto no_tilt = equator_noon;
    no_tilt.axial_tilt_degrees = 0.0;
    const auto overhead_sun = runtime::evaluate_runtime_celestial_frame(0U, no_tilt);
    CHECK(std::abs(overhead_sun.sun_direction.z) < 0.01F);

    auto fast_rotator = equator_noon;
    fast_rotator.rotation_period_seconds = 43'200.0;
    const auto fast_rotation_half_day = runtime::evaluate_runtime_celestial_frame(
        43'200U * world::world_ticks_per_second, fast_rotator
    );
    CHECK(std::abs(fast_rotation_half_day.cos_local_sidereal - noon.cos_local_sidereal) < 0.02F);

    auto retrograde = equator_noon;
    retrograde.rotation_period_seconds = -86'164.0905;
    const auto normal_quarter_day = runtime::evaluate_runtime_celestial_frame(
        21'600U * world::world_ticks_per_second, equator_noon
    );
    const auto retrograde_quarter_day = runtime::evaluate_runtime_celestial_frame(
        21'600U * world::world_ticks_per_second, retrograde
    );
    CHECK(std::abs(retrograde_quarter_day.cos_local_sidereal -
                   normal_quarter_day.cos_local_sidereal) > 1.0F);
    CHECK(std::abs(
        std::hypot(std::hypot(miami_frame.sun_direction.x, miami_frame.sun_direction.y),
                   miami_frame.sun_direction.z) - 1.0F
    ) < 1e-5F);

    auto next_day = runtime::evaluate_runtime_celestial_frame(
        86'400U * world::world_ticks_per_second, equator_noon
    );
    CHECK(next_day.julian_day > noon.julian_day);
    CHECK(next_day.sun_direction.y > 0.8F);

    auto invalid = equator_noon;
    invalid.observer_latitude_degrees = 91.0;
    CHECK(!runtime::runtime_astronomy_settings_valid(invalid));
    invalid = equator_noon;
    invalid.rotation_period_seconds = 0.0;
    CHECK(!runtime::runtime_astronomy_settings_valid(invalid));
    const auto safe = runtime::evaluate_runtime_celestial_frame(0U, invalid);
    CHECK(std::isfinite(safe.sun_direction.x));
    CHECK(std::isfinite(safe.sun_direction.y));
    CHECK(std::isfinite(safe.sun_direction.z));

    const auto paused_frame_a = runtime::evaluate_runtime_celestial_frame(0U, equator_noon);
    const auto paused_frame_b = runtime::evaluate_runtime_celestial_frame(0U, equator_noon);
    CHECK(std::abs(paused_frame_a.sun_direction.x - paused_frame_b.sun_direction.x) < 1e-7F);
    CHECK(std::abs(paused_frame_a.sun_direction.y - paused_frame_b.sun_direction.y) < 1e-7F);
    CHECK(std::abs(paused_frame_a.sun_direction.z - paused_frame_b.sun_direction.z) < 1e-7F);
    CHECK(pi > 3.0);
    std::cout << "solar altitude=" << noon.sun_altitude_radians
              << " moon illumination=" << noon.moon_illumination
              << " stars at night=" << midnight.star_visibility << '\n';
    return 0;
}
