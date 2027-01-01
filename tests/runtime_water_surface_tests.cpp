#include <vice/runtime/water_surface.hpp>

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
    CHECK(published_sample.normal_x == a.normal_x);
    CHECK(published_sample.velocity_y_m_s == a.velocity_y_m_s);
    published_frame.valid = false;
    const auto invalid_frame_sample = evaluate_runtime_water_surface(
        published_frame, settings, 1'250.0, -820.0
    );
    CHECK(invalid_frame_sample.height_m == 0.0F);
    CHECK(invalid_frame_sample.normal_y == 1.0F);
    CHECK(a.height_m == repeat.height_m);
    CHECK(a.normal_x == repeat.normal_x);
    CHECK(a.velocity_y_m_s == repeat.velocity_y_m_s);
    CHECK(std::isfinite(a.height_m));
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
