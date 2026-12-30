#pragma once

#include <vice/render/constant_ring.hpp>
#include <vice/runtime/render_quality.hpp>
#include <vice/runtime/sun_shadow.hpp>
#include <vice/world/clock.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace vice::runtime {

inline constexpr std::size_t runtime_weather_layer_count = 5U;

enum class RuntimeCloudType : std::uint8_t {
    stratus = 0,
    stratocumulus = 1,
    cumulus = 2,
    cumulonimbus = 3,
    cirrus = 4,
};

enum class RuntimeWeatherPreset : std::uint8_t {
    clear = 0,
    partly_cloudy = 1,
    overcast = 2,
    storm = 3,
    doomsday = 4,
};

// Plain input data. Games and external weather adapters can populate this
// value without depending on a network client or renderer-owned objects.
struct RuntimeWeatherLayer {
    RuntimeCloudType type = RuntimeCloudType::stratus;
    float coverage = 0.0F;
    float density = 0.0F;
    float base_altitude_m = 400.0F;
    float top_altitude_m = 1'200.0F;
    float feature_size_m = 2'000.0F;
    float wind_x_m_s = 7.0F;
    float wind_y_m_s = 0.0F;
    float wind_z_m_s = 3.0F;
};

struct RuntimeWeatherState {
    std::array<RuntimeWeatherLayer, runtime_weather_layer_count> layers{};
    float precipitation_mm_h = 0.0F;
    float turbidity = 0.0F;
};

// A transition is evaluated only from WorldClock ticks. The same input state
// and tick therefore produce the same weather frame on every machine.
struct RuntimeWeatherTransition {
    RuntimeWeatherState from{};
    RuntimeWeatherState to{};
    std::uint64_t start_ticks = 0U;
    std::uint64_t duration_ticks = 0U;
    bool enabled = false;
};

struct RuntimeWeatherLayerFrame {
    float wind_offset_x_m = 0.0F;
    float wind_offset_y_m = 0.0F;
    float wind_offset_z_m = 0.0F;
    float origin_mod_x_m = 0.0F;
    float origin_mod_y_m = 0.0F;
    float origin_mod_z_m = 0.0F;
};

struct RuntimeWeatherFrame {
    RuntimeWeatherState state{};
    std::array<RuntimeWeatherLayerFrame, runtime_weather_layer_count> layers{};
    float direct_sun_transmittance = 1.0F;
    float sky_ambient_factor = 1.0F;
    float haze = 0.0F;
};

struct RuntimeVolumetricCloudQualitySettings {
    bool raymarch = false;
    std::uint32_t resolution_scale = 1U;
    std::uint32_t view_steps = 0U;
    std::uint32_t light_steps = 0U;
    float history_weight = 0.0F;
    bool depth_aware_upsample = false;
};

struct RuntimeWeatherHistorySignature {
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    std::uint32_t resolution_scale = 1U;
    double camera_x = 0.0;
    double camera_y = 0.0;
    double camera_z = 0.0;
    float forward_x = 0.0F;
    float forward_y = 0.0F;
    float forward_z = -1.0F;
    bool valid = false;
};

[[nodiscard]] RuntimeWeatherState runtime_weather_preset(RuntimeWeatherPreset preset) noexcept;
[[nodiscard]] bool runtime_weather_state_valid(const RuntimeWeatherState& state) noexcept;
[[nodiscard]] RuntimeWeatherState runtime_weather_interpolate(
    const RuntimeWeatherState& from,
    const RuntimeWeatherState& to,
    float blend
) noexcept;
[[nodiscard]] RuntimeWeatherState runtime_weather_transition_state(
    const RuntimeWeatherTransition& transition,
    std::uint64_t world_ticks
) noexcept;
[[nodiscard]] RuntimeWeatherFrame make_runtime_weather_frame(
    const RuntimeWeatherTransition& transition,
    const world::WorldClock& clock
) noexcept;
[[nodiscard]] RuntimeVolumetricCloudQualitySettings runtime_volumetric_cloud_quality_settings(
    RenderQualityTier tier
) noexcept;
[[nodiscard]] bool runtime_weather_ring_slot_matches(
    std::uint64_t scene_frame_index,
    std::uint32_t active_slot
) noexcept;
[[nodiscard]] bool runtime_weather_history_requires_reset(
    const RuntimeWeatherHistorySignature& previous,
    const RuntimeWeatherHistorySignature& current,
    bool camera_cut = false
) noexcept;
[[nodiscard]] float runtime_weather_sun_transmittance(
    const RuntimeWeatherState& state
) noexcept;
[[nodiscard]] float runtime_weather_sky_ambient_factor(
    const RuntimeWeatherState& state
) noexcept;
[[nodiscard]] RuntimeWeatherState runtime_weather_state_from_cloud_settings(
    const RuntimeCloudWeatherSettings& settings
) noexcept;
[[nodiscard]] RuntimeCloudWeatherSettings runtime_cloud_settings_from_weather_state(
    const RuntimeWeatherState& state
) noexcept;

} // namespace vice::runtime
