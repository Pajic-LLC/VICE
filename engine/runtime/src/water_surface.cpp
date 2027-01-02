#include <vice/runtime/water_surface.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace vice::runtime {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double gravity = 9.80665;

[[nodiscard]] float clamp01(const float value) noexcept {
    return std::clamp(value, 0.0F, 1.0F);
}

[[nodiscard]] float safe_normalize_component(
    const double value,
    const double length
) noexcept {
    return static_cast<float>(value / std::max(length, 1.0e-12));
}

} // namespace

bool runtime_water_surface_settings_valid(
    const RuntimeWaterSurfaceSettings& settings
) noexcept {
    return std::isfinite(settings.steepness) &&
        settings.steepness >= 0.0F && settings.steepness <= 1.0F &&
        std::isfinite(settings.depth_m) && settings.depth_m >= 0.1F &&
        settings.depth_m <= 20'000.0F &&
        std::isfinite(settings.current_x_m_s) &&
        std::abs(settings.current_x_m_s) <= 20.0F &&
        std::isfinite(settings.current_z_m_s) &&
        std::abs(settings.current_z_m_s) <= 20.0F &&
        std::isfinite(settings.phase_scale) &&
        settings.phase_scale >= 0.0F && settings.phase_scale <= 4.0F;
}

RuntimeWaterSurfaceSample evaluate_runtime_water_surface(
    const RuntimeSurfaceEnvironmentFrame& environment,
    const RuntimeWaterSurfaceSettings& settings,
    const double world_x_m,
    const double world_z_m,
    const double world_seconds
) noexcept {
    RuntimeWaterSurfaceSample sample{};
    if (!runtime_water_surface_settings_valid(settings) ||
        !std::isfinite(world_x_m) || !std::isfinite(world_z_m) ||
        !std::isfinite(world_seconds) ||
        !std::isfinite(environment.astronomical_tide_height_m) ||
        !std::isfinite(environment.significant_wave_height_m) ||
        !std::isfinite(environment.dominant_wave_period_s) ||
        !std::isfinite(environment.wave_direction_degrees)) {
        return sample;
    }

    const double tide_height = std::clamp(
        static_cast<double>(environment.astronomical_tide_height_m), -1.0, 1.0
    );
    sample.height_m = static_cast<float>(tide_height);
    const double significant_height = std::clamp(
        static_cast<double>(environment.significant_wave_height_m), 0.0, 12.0
    );
    const double period = std::clamp(
        static_cast<double>(environment.dominant_wave_period_s), 2.0, 18.0
    );
    if (significant_height <= 1.0e-5 || settings.steepness <= 1.0e-5F) {
        sample.velocity_x_m_s = settings.current_x_m_s;
        sample.velocity_z_m_s = settings.current_z_m_s;
        return sample;
    }

    const double base_wavelength = gravity * period * period / (2.0 * pi);
    const double base_direction =
        static_cast<double>(environment.wave_direction_degrees) * pi / 180.0;
    const double current_x = static_cast<double>(settings.current_x_m_s);
    const double current_z = static_cast<double>(settings.current_z_m_s);

    constexpr std::array<double, 4> wavelength_scales{0.38, 0.68, 1.0, 1.55};
    constexpr std::array<double, 4> amplitude_weights{0.16, 0.24, 0.38, 0.22};
    constexpr std::array<double, 4> direction_spread_degrees{-18.0, -6.0, 7.0, 20.0};
    const double amplitude_total = significant_height * 0.5;
    const double steepness = static_cast<double>(settings.steepness);

    double height = 0.0;
    double displacement_x = 0.0;
    double displacement_z = 0.0;
    // Parametric tangents dP/dx and dP/dz for the summed Gerstner surface.
    double tangent_x_x = 1.0;
    double tangent_x_y = 0.0;
    double tangent_x_z = 0.0;
    double tangent_z_x = 0.0;
    double tangent_z_y = 0.0;
    double tangent_z_z = 1.0;
    double velocity_x = 0.0;
    double velocity_y = 0.0;
    double velocity_z = 0.0;
    double total_steepness = 0.0;

    for (std::size_t i = 0; i < wavelength_scales.size(); ++i) {
        const double wavelength = std::max(base_wavelength * wavelength_scales[i], 0.5);
        const double wave_number = 2.0 * pi / wavelength;
        const double dispersion = std::sqrt(
            gravity * wave_number * std::tanh(wave_number * settings.depth_m)
        );
        const double omega = dispersion * settings.phase_scale;
        const double amplitude = amplitude_total * amplitude_weights[i];
        const double direction = base_direction +
            direction_spread_degrees[i] * pi / 180.0;
        const double dir_x = std::cos(direction);
        const double dir_z = std::sin(direction);
        const double current_phase_speed = wave_number *
            (dir_x * current_x + dir_z * current_z);
        const double phase = std::remainder(
            wave_number * (dir_x * world_x_m + dir_z * world_z_m) -
                (omega + current_phase_speed) * world_seconds +
                static_cast<double>(i) * 1.731,
            2.0 * pi
        );
        const double sine = std::sin(phase);
        const double cosine = std::cos(phase);
        const double q = std::min(
            steepness / (wave_number * amplitude * 4.0 + 1.0e-6),
            0.85
        );
        const double qa = q * amplitude;

        height += amplitude * sine;
        displacement_x += qa * dir_x * cosine;
        displacement_z += qa * dir_z * cosine;

        // The horizontal Gerstner orbit changes the surface Jacobian. Build
        // both parametric tangents so the returned normal follows the actual
        // displaced surface, including cross-band interactions.
        const double horizontal_jacobian = qa * wave_number * sine;
        tangent_x_x -= horizontal_jacobian * dir_x * dir_x;
        tangent_x_z -= horizontal_jacobian * dir_x * dir_z;
        tangent_z_x -= horizontal_jacobian * dir_x * dir_z;
        tangent_z_z -= horizontal_jacobian * dir_z * dir_z;
        tangent_x_y += amplitude * wave_number * dir_x * cosine;
        tangent_z_y += amplitude * wave_number * dir_z * cosine;

        velocity_x += qa * omega * dir_x * sine;
        velocity_z += qa * omega * dir_z * sine;
        velocity_y -= amplitude * omega * cosine;
        total_steepness += wave_number * amplitude;
    }

    velocity_x += current_x;
    velocity_z += current_z;
    // Cross(dP/dz, dP/dx) keeps the normal oriented toward +Y.
    const double normal_x =
        tangent_z_y * tangent_x_z - tangent_z_z * tangent_x_y;
    const double normal_y =
        tangent_z_z * tangent_x_x - tangent_z_x * tangent_x_z;
    const double normal_z =
        tangent_z_x * tangent_x_y - tangent_z_y * tangent_x_x;
    const double normal_length = std::sqrt(
        normal_x * normal_x + normal_y * normal_y + normal_z * normal_z
    );
    sample.height_m = static_cast<float>(height + tide_height);
    sample.displacement_x_m = static_cast<float>(displacement_x);
    sample.displacement_z_m = static_cast<float>(displacement_z);
    sample.normal_x = safe_normalize_component(normal_x, normal_length);
    sample.normal_y = safe_normalize_component(normal_y, normal_length);
    sample.normal_z = safe_normalize_component(normal_z, normal_length);
    sample.velocity_x_m_s = static_cast<float>(velocity_x);
    sample.velocity_y_m_s = static_cast<float>(velocity_y);
    sample.velocity_z_m_s = static_cast<float>(velocity_z);
    sample.foam_potential = clamp01(static_cast<float>(
        (total_steepness - 0.08) * 1.8 + steepness * 0.12
    ));
    return sample;
}


RuntimeWaterSurfaceSample evaluate_runtime_water_surface(
    const RuntimeRealityMatrixFrame& frame,
    const RuntimeWaterSurfaceSettings& settings,
    const double world_x_m,
    const double world_z_m
) noexcept {
    if (!frame.valid || !std::isfinite(frame.unix_seconds)) return {};
    return evaluate_runtime_water_surface(
        frame.surface, settings, world_x_m, world_z_m, frame.unix_seconds
    );
}

RuntimeWaterSurfaceSample evaluate_runtime_water_surface_at_world_position(
    const RuntimeRealityMatrixFrame& frame,
    const RuntimeWaterSurfaceSettings& settings,
    const double world_x_m,
    const double world_z_m
) noexcept {
    if (!frame.valid || !std::isfinite(frame.unix_seconds) ||
        !std::isfinite(world_x_m) || !std::isfinite(world_z_m) ||
        !runtime_water_surface_settings_valid(settings)) {
        return {};
    }

    // Invert P(x,z) = (x,z) + horizontal_displacement(x,z). The wave
    // steepness is bounded, so fixed-point iteration converges for the
    // supported surface profile without a general nonlinear solver.
    double parameter_x = world_x_m;
    double parameter_z = world_z_m;
    RuntimeWaterSurfaceSample sample{};
    constexpr int maximum_iterations = 5;
    constexpr double convergence_m = 1.0e-5;
    for (int iteration = 0; iteration < maximum_iterations; ++iteration) {
        sample = evaluate_runtime_water_surface(frame, settings, parameter_x, parameter_z);
        if (!std::isfinite(sample.displacement_x_m) ||
            !std::isfinite(sample.displacement_z_m)) {
            return {};
        }
        const double next_x = world_x_m - static_cast<double>(sample.displacement_x_m);
        const double next_z = world_z_m - static_cast<double>(sample.displacement_z_m);
        const double error_x = next_x - parameter_x;
        const double error_z = next_z - parameter_z;
        parameter_x = next_x;
        parameter_z = next_z;
        if (error_x * error_x + error_z * error_z <= convergence_m * convergence_m) {
            break;
        }
    }
    return evaluate_runtime_water_surface(frame, settings, parameter_x, parameter_z);
}

} // namespace vice::runtime
