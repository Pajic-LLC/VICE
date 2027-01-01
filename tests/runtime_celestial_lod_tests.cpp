#include <vice/runtime/celestial_lod.hpp>

#include <cmath>
#include <iostream>
#include <limits>

#define CHECK(c) do { if (!(c)) { std::cerr << "celestial_lod_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice::runtime;

    RuntimeCelestialBodyLodInput moon{};
    moon.kind = RuntimeCelestialBodyKind::moon;
    moon.physical_radius_km = 1'737.4;
    moon.observer_distance_km = 384'400.0;
    moon.vertical_fov_radians = 1.04719755F;
    moon.viewport_height_pixels = 1080U;
    const auto far_moon = evaluate_runtime_celestial_body_lod(moon);
    CHECK(far_moon.valid);
    CHECK(far_moon.mode == RuntimeCelestialBodyLodMode::analytic_sphere);
    CHECK(far_moon.projected_diameter_pixels > 4.0F);
    CHECK(far_moon.projected_diameter_pixels < 10.0F);

    moon.observer_distance_km = moon.physical_radius_km * 5.0;
    const auto close_moon = evaluate_runtime_celestial_body_lod(moon);
    CHECK(close_moon.valid);
    CHECK(close_moon.mode == RuntimeCelestialBodyLodMode::terrain_streaming);

    moon.observer_distance_km = moon.physical_radius_km * 20.0;
    moon.vertical_fov_radians = 0.52359878F;
    moon.viewport_height_pixels = 2160U;
    const auto approaching_moon = evaluate_runtime_celestial_body_lod(moon);
    CHECK(approaching_moon.valid);
    CHECK(approaching_moon.mode == RuntimeCelestialBodyLodMode::near_field_mesh);

    RuntimeCelestialBodyLodInput sun{};
    sun.kind = RuntimeCelestialBodyKind::star;
    sun.physical_radius_km = 695'700.0;
    sun.observer_distance_km = 149'597'870.7;
    const auto solar = evaluate_runtime_celestial_body_lod(sun);
    CHECK(solar.valid);
    CHECK(solar.mode == RuntimeCelestialBodyLodMode::analytic_sphere);
    sun.observer_distance_km = sun.physical_radius_km * 1.5;
    const auto close_star = evaluate_runtime_celestial_body_lod(sun);
    CHECK(close_star.valid);
    CHECK(close_star.mode == RuntimeCelestialBodyLodMode::analytic_sphere);

    sun.observer_distance_km = 1.0e12;
    const auto point_star = evaluate_runtime_celestial_body_lod(sun);
    CHECK(point_star.valid);
    CHECK(point_star.mode == RuntimeCelestialBodyLodMode::point);

    moon.observer_distance_km = std::numeric_limits<double>::quiet_NaN();
    CHECK(!evaluate_runtime_celestial_body_lod(moon).valid);
    RuntimeCelestialBodyLodSettings invalid{};
    invalid.terrain_distance_radii = 100.0F;
    CHECK(!runtime_celestial_body_lod_settings_valid(invalid));

    return 0;
}
