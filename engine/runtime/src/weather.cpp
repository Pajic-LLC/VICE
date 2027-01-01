#include <vice/runtime/weather.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vice::runtime {
namespace {

constexpr double cloud_period_cells = 32.0;

[[nodiscard]] float smoothstep01(const float value) noexcept {
    const float t = std::clamp(value, 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

[[nodiscard]] float lerp(const float a, const float b, const float t) noexcept {
    return a + (b - a) * t;
}

[[nodiscard]] RuntimeWeatherLayer make_layer(
    const RuntimeCloudType type,
    const float coverage,
    const float density,
    const float base,
    const float top,
    const float feature,
    const float wind_x,
    const float wind_y,
    const float wind_z
) noexcept {
    return RuntimeWeatherLayer{
        .type = type,
        .coverage = coverage,
        .density = density,
        .base_altitude_m = base,
        .top_altitude_m = top,
        .feature_size_m = feature,
        .wind_x_m_s = wind_x,
        .wind_y_m_s = wind_y,
        .wind_z_m_s = wind_z,
    };
}

[[nodiscard]] double positive_modulo(const double value, const double period) noexcept {
    if (!(period > 0.0) || !std::isfinite(value) || !std::isfinite(period)) return 0.0;
    double result = std::fmod(value, period);
    if (result < 0.0) result += period;
    return result;
}

[[nodiscard]] float cloud_coverage(const RuntimeWeatherState& state) noexcept {
    float total = 0.0F;
    for (const auto& layer : state.layers) {
        total += std::clamp(layer.coverage, 0.0F, 1.0F);
    }
    return total / static_cast<float>(runtime_weather_layer_count);
}

[[nodiscard]] RuntimeWeatherState sanitize_state(const RuntimeWeatherState& state) noexcept {
    RuntimeWeatherState result = state;
    for (auto& layer : result.layers) {
        layer.coverage = std::clamp(std::isfinite(layer.coverage) ? layer.coverage : 0.0F, 0.0F, 1.0F);
        layer.density = std::clamp(std::isfinite(layer.density) ? layer.density : 0.0F, 0.0F, 1.0F);
        layer.base_altitude_m = std::isfinite(layer.base_altitude_m) ? layer.base_altitude_m : 0.0F;
        layer.top_altitude_m = std::isfinite(layer.top_altitude_m)
            ? std::max(layer.top_altitude_m, layer.base_altitude_m + 1.0F)
            : layer.base_altitude_m + 1.0F;
        layer.feature_size_m = std::isfinite(layer.feature_size_m)
            ? std::max(layer.feature_size_m, 1.0F) : 1.0F;
        layer.wind_x_m_s = std::isfinite(layer.wind_x_m_s) ? layer.wind_x_m_s : 0.0F;
        layer.wind_y_m_s = std::isfinite(layer.wind_y_m_s) ? layer.wind_y_m_s : 0.0F;
        layer.wind_z_m_s = std::isfinite(layer.wind_z_m_s) ? layer.wind_z_m_s : 0.0F;
    }
    result.precipitation_mm_h = std::clamp(
        std::isfinite(result.precipitation_mm_h) ? result.precipitation_mm_h : 0.0F,
        0.0F, 500.0F
    );
    result.turbidity = std::clamp(
        std::isfinite(result.turbidity) ? result.turbidity : 0.0F, 0.0F, 1.0F
    );
    return result;
}

} // namespace

RuntimeWeatherState runtime_weather_preset(const RuntimeWeatherPreset preset) noexcept {
    RuntimeWeatherState result;
    result.layers = {
        make_layer(RuntimeCloudType::stratus, 0.0F, 0.0F, 350.0F, 1'250.0F, 2'400.0F, 5.0F, 0.0F, 2.0F),
        make_layer(RuntimeCloudType::stratocumulus, 0.0F, 0.0F, 800.0F, 2'600.0F, 2'600.0F, 7.0F, 0.0F, 3.0F),
        make_layer(RuntimeCloudType::cumulus, 0.0F, 0.0F, 1'100.0F, 4'800.0F, 2'200.0F, 9.0F, 0.1F, 4.0F),
        make_layer(RuntimeCloudType::cumulonimbus, 0.0F, 0.0F, 650.0F, 12'500.0F, 3'600.0F, 14.0F, 0.5F, 6.0F),
        make_layer(RuntimeCloudType::cirrus, 0.0F, 0.0F, 7'000.0F, 13'500.0F, 5'200.0F, 18.0F, 0.1F, 8.0F),
    };

    switch (preset) {
    case RuntimeWeatherPreset::clear:
        result.precipitation_mm_h = 0.0F;
        result.turbidity = 0.04F;
        break;
    case RuntimeWeatherPreset::partly_cloudy:
        result.layers[1].coverage = 0.28F;
        result.layers[1].density = 0.42F;
        result.layers[2].coverage = 0.46F;
        result.layers[2].density = 0.62F;
        result.layers[4].coverage = 0.18F;
        result.layers[4].density = 0.24F;
        result.turbidity = 0.12F;
        break;
    case RuntimeWeatherPreset::overcast:
        result.layers[0].coverage = 0.96F;
        result.layers[0].density = 0.86F;
        result.layers[1].coverage = 0.88F;
        result.layers[1].density = 0.78F;
        result.layers[2].coverage = 0.36F;
        result.layers[2].density = 0.54F;
        result.layers[4].coverage = 0.72F;
        result.layers[4].density = 0.45F;
        result.turbidity = 0.48F;
        break;
    case RuntimeWeatherPreset::storm:
        result.layers[0].coverage = 0.55F;
        result.layers[0].density = 0.78F;
        result.layers[1].coverage = 0.80F;
        result.layers[1].density = 0.84F;
        result.layers[2].coverage = 0.78F;
        result.layers[2].density = 0.88F;
        result.layers[3].coverage = 0.98F;
        result.layers[3].density = 0.98F;
        result.layers[4].coverage = 0.52F;
        result.layers[4].density = 0.58F;
        result.precipitation_mm_h = 34.0F;
        result.turbidity = 0.76F;
        break;
    case RuntimeWeatherPreset::doomsday:
        result.layers[0].coverage = 1.0F;
        result.layers[0].density = 1.0F;
        result.layers[1].coverage = 1.0F;
        result.layers[1].density = 1.0F;
        result.layers[2].coverage = 0.98F;
        result.layers[2].density = 1.0F;
        result.layers[3].coverage = 1.0F;
        result.layers[3].density = 1.0F;
        result.layers[4].coverage = 0.88F;
        result.layers[4].density = 0.92F;
        result.precipitation_mm_h = 110.0F;
        result.turbidity = 1.0F;
        break;
    }
    return result;
}

bool runtime_weather_state_valid(const RuntimeWeatherState& state) noexcept {
    if (!std::isfinite(state.precipitation_mm_h) || state.precipitation_mm_h < 0.0F ||
        state.precipitation_mm_h > 500.0F || !std::isfinite(state.turbidity) ||
        state.turbidity < 0.0F || state.turbidity > 1.0F) {
        return false;
    }
    for (std::size_t index = 0U; index < state.layers.size(); ++index) {
        const auto& layer = state.layers[index];
        if (static_cast<std::uint8_t>(layer.type) > static_cast<std::uint8_t>(RuntimeCloudType::cirrus) ||
            !std::isfinite(layer.coverage) || layer.coverage < 0.0F || layer.coverage > 1.0F ||
            !std::isfinite(layer.density) || layer.density < 0.0F || layer.density > 1.0F ||
            !std::isfinite(layer.base_altitude_m) || !std::isfinite(layer.top_altitude_m) ||
            layer.top_altitude_m <= layer.base_altitude_m ||
            std::abs(layer.base_altitude_m) > 100'000.0F ||
            std::abs(layer.top_altitude_m) > 150'000.0F ||
            !std::isfinite(layer.feature_size_m) || layer.feature_size_m < 50.0F ||
            layer.feature_size_m > 500'000.0F ||
            !std::isfinite(layer.wind_x_m_s) || !std::isfinite(layer.wind_y_m_s) ||
            !std::isfinite(layer.wind_z_m_s) ||
            std::abs(layer.wind_x_m_s) > 300.0F ||
            std::abs(layer.wind_y_m_s) > 100.0F ||
            std::abs(layer.wind_z_m_s) > 300.0F) {
            return false;
        }
    }
    return true;
}

RuntimeWeatherState runtime_weather_interpolate(
    const RuntimeWeatherState& from,
    const RuntimeWeatherState& to,
    const float blend
) noexcept {
    const auto a = sanitize_state(from);
    const auto b = sanitize_state(to);
    const float t = smoothstep01(blend);
    RuntimeWeatherState result;
    for (std::size_t index = 0U; index < runtime_weather_layer_count; ++index) {
        const auto& left = a.layers[index];
        const auto& right = b.layers[index];
        auto& output = result.layers[index];
        output.type = t < 0.5F ? left.type : right.type;
        output.coverage = lerp(left.coverage, right.coverage, t);
        output.density = lerp(left.density, right.density, t);
        output.base_altitude_m = lerp(left.base_altitude_m, right.base_altitude_m, t);
        output.top_altitude_m = lerp(left.top_altitude_m, right.top_altitude_m, t);
        output.feature_size_m = lerp(left.feature_size_m, right.feature_size_m, t);
        output.wind_x_m_s = lerp(left.wind_x_m_s, right.wind_x_m_s, t);
        output.wind_y_m_s = lerp(left.wind_y_m_s, right.wind_y_m_s, t);
        output.wind_z_m_s = lerp(left.wind_z_m_s, right.wind_z_m_s, t);
    }
    result.precipitation_mm_h = lerp(a.precipitation_mm_h, b.precipitation_mm_h, t);
    result.turbidity = lerp(a.turbidity, b.turbidity, t);
    return result;
}

RuntimeWeatherState runtime_weather_transition_state(
    const RuntimeWeatherTransition& transition,
    const std::uint64_t world_ticks
) noexcept {
    if (!transition.enabled) return sanitize_state(transition.to);
    if (world_ticks <= transition.start_ticks) return sanitize_state(transition.from);
    if (transition.duration_ticks == 0U) return sanitize_state(transition.to);
    const std::uint64_t elapsed = world_ticks - transition.start_ticks;
    const double raw = static_cast<double>(elapsed) / static_cast<double>(transition.duration_ticks);
    return runtime_weather_interpolate(
        transition.from, transition.to, static_cast<float>(std::clamp(raw, 0.0, 1.0))
    );
}

float runtime_weather_sun_transmittance(const RuntimeWeatherState& input) noexcept {
    const auto state = sanitize_state(input);
    float optical_depth = 0.0F;
    for (const auto& layer : state.layers) {
        if (layer.coverage <= 0.0F || layer.density <= 0.0F) continue;
        const float thickness = std::max(layer.top_altitude_m - layer.base_altitude_m, 0.0F);
        const float normalized_depth = thickness / std::max(layer.feature_size_m, 100.0F);
        const float shape_factor = layer.type == RuntimeCloudType::cirrus ? 0.34F : 2.5F;
        optical_depth += normalized_depth * layer.coverage * layer.density * shape_factor;
    }
    return std::exp(-std::min(optical_depth, 80.0F));
}

float runtime_weather_sky_ambient_factor(const RuntimeWeatherState& input) noexcept {
    const auto state = sanitize_state(input);
    const float coverage = cloud_coverage(state);
    return std::clamp(1.0F - 0.62F * coverage - 0.22F * state.turbidity, 0.18F, 1.0F);
}

RuntimeWeatherFrame make_runtime_weather_frame(
    const RuntimeWeatherTransition& transition,
    const world::WorldClock& clock
) noexcept {
    RuntimeWeatherFrame frame;
    frame.state = runtime_weather_transition_state(transition, clock.ticks);
    // Wind offsets are integrated by RuntimeWeatherWindIntegrator, which the
    // scene renderer owns, so they are left at zero here.
    static_cast<void>(clock);
    frame.direct_sun_transmittance = runtime_weather_sun_transmittance(frame.state);
    frame.sky_ambient_factor = runtime_weather_sky_ambient_factor(frame.state);
    frame.haze = std::clamp(
        frame.state.turbidity + frame.state.precipitation_mm_h / 160.0F,
        0.0F, 1.0F
    );
    return frame;
}

RuntimeAtmosphericOpticsFrame evaluate_runtime_atmospheric_optics(
    const RuntimeWeatherFrame& input
) noexcept {
    // Use the sanitized state used by the weather renderer so authored API
    // inputs and simulated weather produce the same optical response.
    const RuntimeWeatherState state = sanitize_state(input.state);
    RuntimeAtmosphericOpticsFrame result;
    const float rain_mm_h = std::max(state.precipitation_mm_h, 0.0F);
    result.liquid_precipitation = std::clamp(
        std::log1p(rain_mm_h) / std::log1p(25.0F), 0.0F, 1.0F
    );

    // Thin cirrus is the primary halo source. Tall cumulonimbus anvils can
    // contribute too, but ordinary low/mid-level water clouds cannot create
    // a 22-degree ice-crystal halo in this approximation.
    float ice_optical_depth = 0.0F;
    for (const RuntimeWeatherLayer& layer : state.layers) {
        if (layer.coverage <= 0.0F || layer.density <= 0.0F) continue;
        const float thickness = std::max(layer.top_altitude_m - layer.base_altitude_m, 1.0F);
        float crystal_fraction = 0.0F;
        if (layer.type == RuntimeCloudType::cirrus) {
            const float high_base = smoothstep01(
                (layer.base_altitude_m - 4'500.0F) / 3'000.0F
            );
            const float high_top = smoothstep01(
                (layer.top_altitude_m - 6'500.0F) / 2'500.0F
            );
            const float vertical_presence = smoothstep01(thickness / 1'500.0F);
            crystal_fraction = high_base * high_top * vertical_presence;
        } else if (layer.type == RuntimeCloudType::cumulonimbus) {
            const float above_tropopause = std::max(
                layer.top_altitude_m - std::max(layer.base_altitude_m, 7'000.0F), 0.0F
            );
            const float high_fraction = std::clamp(above_tropopause / thickness, 0.0F, 1.0F);
            const float anvil_presence = smoothstep01(
                (layer.top_altitude_m - 7'500.0F) / 4'000.0F
            );
            crystal_fraction = 0.55F * high_fraction * anvil_presence;
        }
        ice_optical_depth += layer.coverage * layer.density * crystal_fraction * 1.6F;
    }
    result.ice_crystal_coverage = std::clamp(
        1.0F - std::exp(-ice_optical_depth), 0.0F, 1.0F
    );
    result.aerosol_turbidity = std::clamp(state.turbidity, 0.0F, 1.0F);
    result.solar_visibility = std::clamp(
        std::isfinite(input.direct_sun_transmittance)
            ? input.direct_sun_transmittance : 0.0F,
        0.0F, 1.0F
    );
    return result;
}

RuntimeVolumetricCloudQualitySettings runtime_volumetric_cloud_quality_settings(
    const RenderQualityTier tier
) noexcept {
    switch (tier) {
    case RenderQualityTier::low:
        return {false, 1U, 0U, 0U, 0.0F, false};
    case RenderQualityTier::automatic:
    case RenderQualityTier::medium:
        return {true, 4U, 12U, 2U, 0.88F, true};
    case RenderQualityTier::high:
        return {true, 2U, 32U, 5U, 0.92F, true};
    case RenderQualityTier::ultra:
        return {true, 1U, 48U, 8U, 0.95F, true};
    }
    return {};
}

bool runtime_weather_ring_slot_matches(
    const std::uint64_t scene_frame_index,
    const std::uint32_t active_slot
) noexcept {
    return active_slot == render::frame_upload_slot_for_index(scene_frame_index);
}

bool runtime_weather_history_requires_reset(
    const RuntimeWeatherHistorySignature& previous,
    const RuntimeWeatherHistorySignature& current,
    const bool camera_cut
) noexcept {
    if (camera_cut || !previous.valid || !current.valid ||
        previous.width != current.width || previous.height != current.height ||
        previous.resolution_scale != current.resolution_scale) {
        return true;
    }
    const double dx = current.camera_x - previous.camera_x;
    const double dy = current.camera_y - previous.camera_y;
    const double dz = current.camera_z - previous.camera_z;
    const double distance_squared = dx * dx + dy * dy + dz * dz;
    if (distance_squared > 250.0 * 250.0) return true;
    const double old_length = std::sqrt(
        static_cast<double>(previous.forward_x) * previous.forward_x +
        static_cast<double>(previous.forward_y) * previous.forward_y +
        static_cast<double>(previous.forward_z) * previous.forward_z
    );
    const double new_length = std::sqrt(
        static_cast<double>(current.forward_x) * current.forward_x +
        static_cast<double>(current.forward_y) * current.forward_y +
        static_cast<double>(current.forward_z) * current.forward_z
    );
    if (old_length < 1.0e-6 || new_length < 1.0e-6) return true;
    const double alignment = (
        static_cast<double>(previous.forward_x) * current.forward_x +
        static_cast<double>(previous.forward_y) * current.forward_y +
        static_cast<double>(previous.forward_z) * current.forward_z
    ) / (old_length * new_length);
    return alignment < 0.72;
}

RuntimeWeatherState runtime_weather_state_from_cloud_settings(
    const RuntimeCloudWeatherSettings& settings
) noexcept {
    RuntimeWeatherState result = runtime_weather_preset(RuntimeWeatherPreset::clear);
    auto& layer = result.layers[static_cast<std::size_t>(RuntimeCloudType::stratocumulus)];
    if (runtime_cloud_weather_settings_valid(settings)) {
        layer.coverage = settings.coverage;
        layer.density = settings.density;
        layer.base_altitude_m = std::max(settings.altitude_m - 600.0F, 100.0F);
        layer.top_altitude_m = settings.altitude_m + 600.0F;
        layer.feature_size_m = settings.feature_size_m;
        const float direction_length = std::sqrt(
            settings.wind_direction_x * settings.wind_direction_x +
            settings.wind_direction_z * settings.wind_direction_z
        );
        const float inverse_direction = direction_length > 1.0e-5F
            ? 1.0F / direction_length : 0.0F;
        layer.wind_x_m_s = settings.wind_speed_m_s *
            (direction_length > 1.0e-5F ? settings.wind_direction_x * inverse_direction : 1.0F);
        layer.wind_z_m_s = settings.wind_speed_m_s *
            (direction_length > 1.0e-5F ? settings.wind_direction_z * inverse_direction : 0.0F);
    }
    return result;
}

RuntimeCloudWeatherSettings runtime_cloud_settings_from_weather_state(
    const RuntimeWeatherState& input
) noexcept {
    const auto state = sanitize_state(input);
    float weight_sum = 0.0F;
    float altitude = 0.0F;
    float feature = 0.0F;
    float wind_x = 0.0F;
    float wind_z = 0.0F;
    float coverage = 0.0F;
    float density = 0.0F;
    for (const auto& layer : state.layers) {
        const float weight = layer.coverage * layer.density;
        const float safe_weight = std::max(weight, 0.01F);
        weight_sum += safe_weight;
        coverage = std::max(coverage, layer.coverage);
        density = std::max(density, layer.density);
        altitude += (layer.base_altitude_m + layer.top_altitude_m) * 0.5F * safe_weight;
        feature += layer.feature_size_m * safe_weight;
        wind_x += layer.wind_x_m_s * safe_weight;
        wind_z += layer.wind_z_m_s * safe_weight;
    }
    const float denominator = std::max(weight_sum, 0.01F);
    const float average_x = wind_x / denominator;
    const float average_z = wind_z / denominator;
    const float wind_speed = std::sqrt(average_x * average_x + average_z * average_z);
    const float inverse_speed = wind_speed > 1.0e-5F ? 1.0F / wind_speed : 0.0F;
    return RuntimeCloudWeatherSettings{
        .coverage = coverage,
        .density = density,
        .altitude_m = altitude / denominator,
        .feature_size_m = std::max(feature / denominator, 50.0F),
        .wind_speed_m_s = wind_speed,
        .wind_direction_x = wind_speed > 1.0e-5F ? average_x * inverse_speed : 1.0F,
        .wind_direction_z = wind_speed > 1.0e-5F ? average_z * inverse_speed : 0.0F,
    };
}


namespace {

} // namespace

void runtime_weather_integrate_wind(
    RuntimeWeatherWindIntegrator& integrator,
    RuntimeWeatherFrame& frame,
    const RuntimeCloudWeatherSettings& analytic,
    const std::uint64_t world_ticks
) noexcept {
    constexpr double ticks_per_second = static_cast<double>(world::world_ticks_per_second);
    const double seconds = static_cast<double>(world_ticks) / ticks_per_second;

    std::array<double, runtime_weather_layer_count> wind_x{};
    std::array<double, runtime_weather_layer_count> wind_y{};
    std::array<double, runtime_weather_layer_count> wind_z{};
    for (std::size_t index = 0U; index < runtime_weather_layer_count; ++index) {
        const auto& layer = frame.state.layers[index];
        wind_x[index] = std::isfinite(layer.wind_x_m_s) ? layer.wind_x_m_s : 0.0;
        wind_y[index] = std::isfinite(layer.wind_y_m_s) ? layer.wind_y_m_s : 0.0;
        wind_z[index] = std::isfinite(layer.wind_z_m_s) ? layer.wind_z_m_s : 0.0;
    }
    double analytic_x = 0.0;
    double analytic_z = 0.0;
    if (runtime_cloud_weather_settings_valid(analytic)) {
        const double length = std::sqrt(
            static_cast<double>(analytic.wind_direction_x) * analytic.wind_direction_x +
            static_cast<double>(analytic.wind_direction_z) * analytic.wind_direction_z
        );
        if (length > 1.0e-6) {
            analytic_x = analytic.wind_speed_m_s * analytic.wind_direction_x / length;
            analytic_z = analytic.wind_speed_m_s * analytic.wind_direction_z / length;
        }
    }

    const bool reseed = !integrator.seeded || world_ticks < integrator.last_ticks;
    if (reseed) {
        for (std::size_t index = 0U; index < runtime_weather_layer_count; ++index) {
            integrator.offset_x_m[index] = seconds * wind_x[index];
            integrator.offset_y_m[index] = seconds * wind_y[index];
            integrator.offset_z_m[index] = seconds * wind_z[index];
        }
        integrator.analytic_offset_x_m = seconds * analytic_x;
        integrator.analytic_offset_z_m = seconds * analytic_z;
    } else if (world_ticks > integrator.last_ticks) {
        const double dt = static_cast<double>(world_ticks - integrator.last_ticks) / ticks_per_second;
        // Trapezoidal integration: exact for constant wind and for linear wind
        // ramps, and continuous when the wind changes.
        for (std::size_t index = 0U; index < runtime_weather_layer_count; ++index) {
            integrator.offset_x_m[index] +=
                0.5 * (integrator.previous_wind_x_m_s[index] + wind_x[index]) * dt;
            integrator.offset_y_m[index] +=
                0.5 * (integrator.previous_wind_y_m_s[index] + wind_y[index]) * dt;
            integrator.offset_z_m[index] +=
                0.5 * (integrator.previous_wind_z_m_s[index] + wind_z[index]) * dt;
        }
        integrator.analytic_offset_x_m +=
            0.5 * (integrator.previous_analytic_wind_x_m_s + analytic_x) * dt;
        integrator.analytic_offset_z_m +=
            0.5 * (integrator.previous_analytic_wind_z_m_s + analytic_z) * dt;
    }
    integrator.seeded = true;
    integrator.last_ticks = world_ticks;
    for (std::size_t index = 0U; index < runtime_weather_layer_count; ++index) {
        integrator.previous_wind_x_m_s[index] = wind_x[index];
        integrator.previous_wind_y_m_s[index] = wind_y[index];
        integrator.previous_wind_z_m_s[index] = wind_z[index];
        frame.layers[index].wind_offset_x_m = static_cast<float>(integrator.offset_x_m[index]);
        frame.layers[index].wind_offset_y_m = static_cast<float>(integrator.offset_y_m[index]);
        frame.layers[index].wind_offset_z_m = static_cast<float>(integrator.offset_z_m[index]);
    }
    integrator.previous_analytic_wind_x_m_s = analytic_x;
    integrator.previous_analytic_wind_z_m_s = analytic_z;
}

float runtime_cloud_sample_offset_m(const double wind_offset_m, const double period_m) noexcept {
    if (!std::isfinite(wind_offset_m)) return 0.0F;
    if (!(period_m > 0.0) || !std::isfinite(period_m)) {
        return static_cast<float>(-wind_offset_m);
    }
    return static_cast<float>(positive_modulo(-wind_offset_m, period_m));
}

RuntimeWeatherPlanetFrame runtime_weather_planet_frame(
    const bool has_planet,
    const double center_x,
    const double center_y,
    const double center_z,
    const double radius_m,
    const double camera_x,
    const double camera_y,
    const double camera_z
) noexcept {
    RuntimeWeatherPlanetFrame result;
    const bool finite_inputs = std::isfinite(center_x) && std::isfinite(center_y) &&
        std::isfinite(center_z) && std::isfinite(radius_m) && std::isfinite(camera_x) &&
        std::isfinite(camera_y) && std::isfinite(camera_z);
    if (!has_planet || !finite_inputs || radius_m < 1'000.0) {
        result.spherical = false;
        result.camera_altitude_m = std::isfinite(camera_y) ? camera_y : 0.0;
        return result;
    }
    result.spherical = true;
    result.radius_m = static_cast<float>(radius_m);
    result.center_from_camera_x = center_x - camera_x;
    result.center_from_camera_y = center_y - camera_y;
    result.center_from_camera_z = center_z - camera_z;
    const double distance = std::sqrt(
        result.center_from_camera_x * result.center_from_camera_x +
        result.center_from_camera_y * result.center_from_camera_y +
        result.center_from_camera_z * result.center_from_camera_z
    );
    result.camera_altitude_m = distance - radius_m;
    return result;
}

bool runtime_weather_has_visible_clouds(
    const RuntimeWeatherState& state
) noexcept {
    for (const auto& layer : state.layers) {
        if (std::isfinite(layer.coverage) && std::isfinite(layer.density) &&
            std::isfinite(layer.base_altitude_m) && std::isfinite(layer.top_altitude_m) &&
            layer.coverage > 0.001F && layer.density > 0.001F &&
            layer.top_altitude_m > layer.base_altitude_m) {
            return true;
        }
    }
    return false;
}

bool runtime_weather_state_jumped(
    const RuntimeWeatherState& previous,
    const RuntimeWeatherState& current
) noexcept {
    if (std::abs(previous.precipitation_mm_h - current.precipitation_mm_h) > 5.0F ||
        std::abs(previous.turbidity - current.turbidity) > 0.25F) {
        return true;
    }
    for (std::size_t index = 0U; index < runtime_weather_layer_count; ++index) {
        const auto& a = previous.layers[index];
        const auto& b = current.layers[index];
        if (a.type != b.type ||
            std::abs(a.coverage - b.coverage) > 0.2F ||
            std::abs(a.density - b.density) > 0.2F ||
            std::abs(a.base_altitude_m - b.base_altitude_m) > 250.0F ||
            std::abs(a.top_altitude_m - b.top_altitude_m) > 500.0F ||
            std::abs(a.feature_size_m - b.feature_size_m) > 0.25F * std::max(a.feature_size_m, 1.0F)) {
            return true;
        }
    }
    return false;
}

} // namespace vice::runtime
