#include <vice/runtime/water_surface.hpp>
#include <vice/runtime/water_buoyancy.hpp>
#include <vice/runtime/water_buoyancy_physics.hpp>
#include <vice/runtime/vegetation_response.hpp>
#include <vice/runtime/water_surface_renderer.hpp>

#include <cmath>
#include <iostream>
#include <limits>

#define CHECK(c) do { if (!(c)) { std::cerr << "water_surface_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice::runtime;

    RuntimeSurfaceEnvironmentFrame calm{};
    const RuntimeWaterSurfaceSettings settings{};
    const auto flat = evaluate_runtime_water_surface(calm, settings, 120.0, -80.0, 42.0);
    CHECK(flat.height_m == 0.0F);
    calm.astronomical_tide_height_m = 0.4F;
    const auto tidal = evaluate_runtime_water_surface(calm, settings, 120.0, -80.0, 42.0);
    CHECK(std::abs(tidal.height_m - 0.4F) < 1.0e-6F);
    calm.astronomical_tide_height_m = 0.0F;
    CHECK(flat.normal_x == 0.0F && flat.normal_y == 1.0F && flat.normal_z == 0.0F);
    RuntimeWaterSurfaceSettings calm_current = settings;
    calm_current.current_x_m_s = 0.75F;
    calm_current.current_z_m_s = -0.25F;
    const auto still_current = evaluate_runtime_water_surface(
        calm, calm_current, 120.0, -80.0, 42.0
    );
    CHECK(still_current.velocity_x_m_s == 0.75F);
    CHECK(still_current.velocity_z_m_s == -0.25F);

    RuntimeSurfaceEnvironmentFrame sea{};
    sea.significant_wave_height_m = 2.4F;
    sea.dominant_wave_period_s = 8.5F;
    sea.wave_direction_degrees = 34.0F;

    // Water buoyancy consumes the published frame and produces bounded, repeatable impulses.
    RuntimeRealityMatrixFrame calm_frame{};
    calm_frame.valid = true;
    calm_frame.unix_seconds = 1'000.0;
    RuntimeWaterBuoyancyBodyDesc hull;
    hull.displaced_volume_m3 = 1.2F;
    hull.half_height_m = 0.5F;
    hull.drag_area_m2 = 2.0F;
    RuntimeWaterBuoyancyBodySnapshot hull_state;
    hull_state.world_position = {100.0, -0.25, 200.0};
    hull_state.mass_kg = 450.0F;
    hull_state.linear_velocity_m_s = {3.0F, 0.0F, 0.0F};
    RuntimeWaterBuoyancySettings buoyancy_settings;
    const auto buoyant = evaluate_runtime_water_buoyancy(
        hull_state, hull, buoyancy_settings, calm_frame, 0.0, 1.0F / 60.0F
    );
    CHECK(buoyant.valid);
    CHECK(buoyant.submerged_fraction > 0.0F && buoyant.submerged_fraction < 1.0F);
    CHECK(buoyant.buoyancy_force_newtons > 0.0F);
    CHECK(buoyant.impulse_newton_seconds.y > 0.0F);
    CHECK(buoyant.impulse_newton_seconds.x < 0.0F);
    hull_state.world_position.y = 3.0;
    const auto above_water = evaluate_runtime_water_buoyancy(
        hull_state, hull, buoyancy_settings, calm_frame, 0.0, 1.0F / 60.0F
    );
    CHECK(above_water.valid);
    CHECK(above_water.submerged_fraction == 0.0F);
    CHECK(above_water.buoyancy_force_newtons == 0.0F);
    CHECK(above_water.impulse_newton_seconds.y == 0.0F);
    hull_state.linear_velocity_m_s = {4.0F, 0.0F, 0.0F};
    const auto dry_moving_hull = evaluate_runtime_water_buoyancy(
        hull_state, hull, buoyancy_settings, calm_frame, 0.0, 1.0F / 60.0F
    );
    CHECK(dry_moving_hull.valid);
    CHECK(dry_moving_hull.impulse_newton_seconds.x == 0.0F);
    CHECK(dry_moving_hull.impulse_newton_seconds.y == 0.0F);
    hull_state.linear_velocity_m_s = {};
    hull_state.world_position.y = -0.5;
    hull_state.linear_velocity_m_s = {};
    const auto fully_submerged = evaluate_runtime_water_buoyancy(
        hull_state, hull, buoyancy_settings, calm_frame, 0.0, 1.0F / 60.0F
    );
    CHECK(fully_submerged.valid);
    CHECK(fully_submerged.submerged_fraction == 1.0F);

    // Vegetation response uses the same meteorology/surface state as terrain and water.
    RuntimeRealityMatrixFrame foliage_frame{};
    foliage_frame.valid = true;
    foliage_frame.meteorology.temperature_c = -3.0F;
    foliage_frame.meteorology.wind_speed_m_s = 13.0F;
    foliage_frame.meteorology.wind_direction_deg = 22.0F;
    foliage_frame.surface.vegetation_moisture = 0.72F;
    foliage_frame.surface.vegetation_heat_stress = 0.15F;
    foliage_frame.surface.canopy_wetness = 0.8F;
    foliage_frame.surface.snow_water_equivalent_mm = 14.0F;
    foliage_frame.storm.convective_intensity = 0.6F;
    const auto foliage = evaluate_runtime_vegetation_response(
        foliage_frame, RuntimeVegetationSpeciesSettings{}
    );
    CHECK(foliage.wind_speed_m_s > 10.0F);
    CHECK(std::abs(foliage.wind_direction_world.x - std::cos(22.0F * 0.01745329252F)) < 1.0e-5F);
    CHECK(std::abs(foliage.wind_direction_world.z - std::sin(22.0F * 0.01745329252F)) < 1.0e-5F);
    CHECK(foliage.bend_angle_radians > 0.0F);
    CHECK(foliage.canopy_wetness > 0.0F);
    CHECK(foliage.snow_load_kg_m2 > 0.0F);
    CHECK(foliage.frost_coverage > 0.0F);
    const auto foliage_tip = deform_runtime_vegetation_vertex(
        {0.0F, 2.0F, 0.0F}, {0.0F, 0.0F, 1.0F}, 2.0F, foliage
    );
    CHECK(std::isfinite(foliage_tip.position.x));
    CHECK(std::isfinite(foliage_tip.position.y));
    CHECK(std::isfinite(foliage_tip.normal.z));
    CHECK(std::abs(foliage_tip.position.x) + std::abs(foliage_tip.position.z) > 1.0e-4F);

    // Water renderer exposes a valid vertex layout and bounded tessellation settings.
    const auto water_layout = runtime_water_surface_vertex_layout();
    CHECK(vice::render::is_valid(water_layout));
    CHECK(water_layout.stride == 8U * sizeof(float));
    CHECK(water_layout.attributes.size() == 3U);
    CHECK(water_layout.attributes[2].format == vice::render::VertexFormat::float32x2);
    const auto water_motion_layout = runtime_water_surface_motion_vertex_layout();
    CHECK(vice::render::is_valid(water_motion_layout));
    CHECK(water_motion_layout.stride == 6U * sizeof(float));
    CHECK(water_motion_layout.attributes.size() == 2U);
    CHECK(water_motion_layout.attributes[0].format == vice::render::VertexFormat::float32x3);
    CHECK(water_motion_layout.attributes[1].format == vice::render::VertexFormat::float32x3);
    RuntimeWaterSurfaceRenderer water_renderer{16U};
    CHECK(water_renderer.valid());
    CHECK(water_renderer.grid_resolution() == 16U);
    RuntimeWaterSurfaceRenderer invalid_water_renderer{4U};
    CHECK(!invalid_water_renderer.valid());
    const auto a = evaluate_runtime_water_surface(sea, settings, 1'250.0, -820.0, 12'345.0);
    const auto repeat = evaluate_runtime_water_surface(sea, settings, 1'250.0, -820.0, 12'345.0);
    RuntimeRealityMatrixFrame published_frame{};
    published_frame.valid = true;
    published_frame.unix_seconds = 12'345.0;
    published_frame.surface = sea;
    const auto published_sample = evaluate_runtime_water_surface(
        published_frame, settings, 1'250.0, -820.0
    );
    CHECK(published_sample.height_m == a.height_m);
    CHECK(published_sample.displacement_x_m == a.displacement_x_m);
    CHECK(published_sample.displacement_z_m == a.displacement_z_m);
    CHECK(published_sample.normal_x == a.normal_x);
    CHECK(published_sample.velocity_y_m_s == a.velocity_y_m_s);

    // A displaced surface parameter point must map back to the same height
    // when queried at its Eulerian world-space position (as a hull does).
    const auto eulerian_sample = evaluate_runtime_water_surface_at_world_position(
        published_frame,
        settings,
        1'250.0 + static_cast<double>(a.displacement_x_m),
        -820.0 + static_cast<double>(a.displacement_z_m)
    );
    CHECK(eulerian_sample.height_m == a.height_m ||
        std::abs(eulerian_sample.height_m - a.height_m) < 1.0e-3F);
    CHECK(std::abs(eulerian_sample.displacement_x_m - a.displacement_x_m) < 1.0e-3F);
    CHECK(std::abs(eulerian_sample.displacement_z_m - a.displacement_z_m) < 1.0e-3F);

    RuntimeRealityMatrixFrame wave_frame = published_frame;
    wave_frame.surface = sea;
    const auto parametric_wave_point = evaluate_runtime_water_surface(
        wave_frame, settings, 1'250.0, -820.0
    );
    RuntimeWaterBuoyancyBodySnapshot wave_hull_state;
    wave_hull_state.world_position = {
        1'250.0 + static_cast<double>(parametric_wave_point.displacement_x_m),
        static_cast<double>(parametric_wave_point.height_m),
        -820.0 + static_cast<double>(parametric_wave_point.displacement_z_m),
    };
    wave_hull_state.mass_kg = 450.0F;
    const auto wave_buoyancy = evaluate_runtime_water_buoyancy(
        wave_hull_state, hull, buoyancy_settings, wave_frame, 0.0, 1.0F / 60.0F
    );
    CHECK(wave_buoyancy.valid);
    CHECK(std::abs(wave_buoyancy.surface_height_world_m - parametric_wave_point.height_m) < 1.0e-3F);
    CHECK(std::abs(wave_buoyancy.submerged_fraction - 0.5F) < 1.0e-3F);

    published_frame.valid = false;
    const auto invalid_frame_sample = evaluate_runtime_water_surface(
        published_frame, settings, 1'250.0, -820.0
    );
    CHECK(invalid_frame_sample.height_m == 0.0F);
    CHECK(invalid_frame_sample.normal_y == 1.0F);
    CHECK(a.height_m == repeat.height_m);
    CHECK(a.displacement_x_m == repeat.displacement_x_m);
    CHECK(a.displacement_z_m == repeat.displacement_z_m);
    CHECK(a.normal_x == repeat.normal_x);
    CHECK(a.velocity_y_m_s == repeat.velocity_y_m_s);
    CHECK(std::isfinite(a.height_m));
    CHECK(std::isfinite(a.displacement_x_m));
    CHECK(std::isfinite(a.displacement_z_m));
    CHECK(std::abs(a.displacement_x_m) + std::abs(a.displacement_z_m) > 1.0e-4F);
    CHECK(std::isfinite(a.velocity_x_m_s));
    CHECK(std::isfinite(a.velocity_y_m_s));
    CHECK(std::isfinite(a.velocity_z_m_s));
    const float normal_length = std::sqrt(
        a.normal_x * a.normal_x + a.normal_y * a.normal_y + a.normal_z * a.normal_z
    );
    CHECK(std::abs(normal_length - 1.0F) < 1.0e-4F);
    CHECK(a.foam_potential >= 0.0F && a.foam_potential <= 1.0F);

    const auto later = evaluate_runtime_water_surface(
        sea, settings, 1'250.0, -820.0, 12'346.0
    );
    CHECK(std::abs(later.height_m - a.height_m) > 1.0e-5F);
    CHECK(
        std::abs(later.displacement_x_m - a.displacement_x_m) +
        std::abs(later.displacement_z_m - a.displacement_z_m) > 1.0e-5F
    );

    RuntimeWaterSurfaceSettings current_only = settings;
    current_only.phase_scale = 0.0F;
    current_only.current_x_m_s = 1.25F;
    current_only.current_z_m_s = -0.5F;
    const auto current_sample = evaluate_runtime_water_surface(
        sea, current_only, 1'250.0, -820.0, 12'345.0
    );
    CHECK(std::abs(current_sample.velocity_x_m_s - 1.25F) < 1.0e-5F);
    CHECK(std::abs(current_sample.velocity_z_m_s + 0.5F) < 1.0e-5F);

    RuntimeWaterSurfaceSettings shallow = settings;
    shallow.depth_m = 2.0F;
    const auto shallow_sample = evaluate_runtime_water_surface(
        sea, shallow, 1'250.0, -820.0, 12'345.0
    );
    CHECK(std::isfinite(shallow_sample.height_m));

    RuntimeWaterSurfaceSettings invalid = settings;
    invalid.depth_m = std::numeric_limits<float>::quiet_NaN();
    CHECK(!runtime_water_surface_settings_valid(invalid));
    const auto safe = evaluate_runtime_water_surface(sea, invalid, 0.0, 0.0, 0.0);
    CHECK(safe.height_m == 0.0F);
    CHECK(safe.normal_y == 1.0F);

    return 0;
}
