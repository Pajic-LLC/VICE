#pragma once

#include <vice/runtime/astronomy.hpp>
#include <vice/runtime/night_sky.hpp>
#include <vice/runtime/planets.hpp>
#include <vice/runtime/weather.hpp>
#include <vice/runtime/weather_sim.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vice::runtime {

// Compile-time shipping gate. Shipping builds compile out debug overrides and
// time/weather scrubbing so retail behavior remains untouched.
#if defined(VICE_SHIPPING_BUILD) && VICE_SHIPPING_BUILD
inline constexpr bool runtime_environment_debug_compiled = false;
#else
inline constexpr bool runtime_environment_debug_compiled = true;
#endif

struct UtcDateTime {
    std::int32_t year = 2025;
    std::uint32_t month = 1U;
    std::uint32_t day = 1U;
    std::uint32_t hour = 12U;
    std::uint32_t minute = 0U;
    double second = 0.0;

    [[nodiscard]] double time_of_day_hours() const noexcept {
        return static_cast<double>(hour) + static_cast<double>(minute) / 60.0 + second / 3600.0;
    }
};

[[nodiscard]] UtcDateTime unix_seconds_to_utc(double unix_seconds) noexcept;
[[nodiscard]] std::optional<double> utc_to_unix_seconds(const UtcDateTime& dt) noexcept;
[[nodiscard]] std::optional<double> parse_iso8601_utc(std::string_view text) noexcept;
[[nodiscard]] std::optional<double> parse_time_of_day_seconds(std::string_view text) noexcept;
[[nodiscard]] std::string format_iso8601_utc(double unix_seconds);

[[nodiscard]] std::optional<RuntimeWeatherPreset> parse_weather_preset_name(std::string_view name) noexcept;
[[nodiscard]] std::string_view weather_preset_name(RuntimeWeatherPreset preset) noexcept;

struct RuntimeWeatherParameterPatch {
    std::optional<float> coverage;
    std::optional<float> density;
    std::optional<float> precipitation_mm_h;
    std::optional<float> turbidity;
    std::optional<float> wind_x_m_s;
    std::optional<float> wind_z_m_s;
};

struct RuntimeEnvironmentDebugState {
    bool active = false;

    // Time control
    bool paused = false;
    double time_scale = 1.0;
    double base_unix_seconds = 1'735'732'800.0; // 2025-01-01T12:00:00Z
    double elapsed_simulated_seconds = 0.0;
    // When > 0, cycles a full 24h (86400 s) in this many wall seconds.
    double cycle_24h_period_seconds = 0.0;

    // Sun override (optional direct elevation/azimuth in degrees)
    bool sun_override_enabled = false;
    float sun_elevation_degrees = 45.0F;
    float sun_azimuth_degrees = 180.0F;

    // Moon overrides
    std::optional<float> moon_phase_override;
    bool moon_direction_override_enabled = false;
    float moon_elevation_degrees = 35.0F;
    float moon_azimuth_degrees = 120.0F;

    // Capture camera orientation override. Independent of `active`: it never
    // switches the debug clock on, so time, sun, moon and weather stay as the
    // project and the other overrides define them.
    bool camera_override_enabled = false;
    float camera_yaw_degrees = 0.0F;
    float camera_pitch_degrees = 0.0F;

    // Render isolation switches for captures (ADR 0063). Independent of `active`.
    bool bloom_enabled = true;
    float ibl_scale = 1.0F;

    // Weather control
    bool weather_override_enabled = false;
    RuntimeWeatherPreset weather_preset = RuntimeWeatherPreset::partly_cloudy;
    RuntimeWeatherState weather_state = runtime_weather_preset(RuntimeWeatherPreset::partly_cloudy);
    RuntimeWeatherState weather_blend_from = runtime_weather_preset(RuntimeWeatherPreset::partly_cloudy);
    RuntimeWeatherState weather_blend_to = runtime_weather_preset(RuntimeWeatherPreset::partly_cloudy);
    double weather_blend_elapsed_seconds = 0.0;
    double weather_blend_duration_seconds = 0.0;
    bool weather_blend_active = false;
    bool weather_cycle_enabled = false;
    double weather_cycle_period_seconds = 120.0;
    double weather_cycle_elapsed_seconds = 0.0;

    // Weather simulation knobs (optional debug overrides on top of base sim settings)
    std::optional<std::uint64_t> weather_sim_seed_override;
    std::optional<float> weather_sim_coastal_override;
};

// Compact, token-efficient telemetry snapshot for HUD, CLI, MCP, and captures.
struct RuntimeEnvironmentDebugPlanet {
    float altitude_degrees = 0.0F;
    float azimuth_degrees = 0.0F;
    float apparent_magnitude = 0.0F;
    float ra_degrees = 0.0F;
    float dec_degrees = 0.0F;
};

struct RuntimeEnvironmentDebugSnapshot {
    bool active = false;
    bool paused = false;
    double unix_seconds = 1'735'732'800.0;
    std::string utc_iso8601;
    double time_of_day_hours = 12.0;
    double time_scale = 1.0;
    double cycle_24h_period_seconds = 0.0;

    bool sun_override = false;
    float sun_elevation_degrees = 0.0F;
    float sun_azimuth_degrees = 0.0F;
    math::Vec3 sun_direction{0.0F, 1.0F, 0.0F};

    bool moon_phase_override = false;
    bool moon_direction_override = false;
    float moon_phase = 0.0F;
    float moon_illumination = 0.0F;
    float moon_elevation_degrees = 0.0F;
    float moon_azimuth_degrees = 0.0F;
    float moon_direct_intensity = 0.0F;
    float moon_ambient_intensity = 0.0F;
    math::Vec3 moon_direction{0.0F, 1.0F, 0.0F};

    bool weather_override = false;
    bool weather_cycle = false;
    double weather_cycle_period_seconds = 0.0;
    RuntimeWeatherPreset weather_preset = RuntimeWeatherPreset::partly_cloudy;
    float cloud_coverage = 0.0F;
    float precipitation_mm_h = 0.0F;
    float turbidity = 0.0F;

    RuntimeWeatherSource weather_source = RuntimeWeatherSource::simulation;
    std::uint64_t weather_sim_seed = default_runtime_weather_sim_seed;
    float weather_sim_coastal_factor = 0.55F;
    RuntimeWeatherRegime weather_regime = RuntimeWeatherRegime::fair;
    float temperature_c = 20.0F;
    float relative_humidity = 0.5F;
    float pressure_hpa = 1013.25F;
    float wind_speed_m_s = 5.0F;
    float wind_direction_deg = 90.0F;
    float visibility_m = 20'000.0F;
    float fog_density = 0.0F;
    float surface_wetness = 0.0F;

    // Naked-eye planets (Mercury..Saturn) from the JPL approximate ephemeris (ADR 0061).
    std::array<RuntimeEnvironmentDebugPlanet, solar_system_planet_count> planets{};

    // Milky Way and airglow (ADR 0062).
    float galactic_center_altitude_degrees = 0.0F;
    float galactic_center_azimuth_degrees = 0.0F;
    float milky_way_factor = 0.0F;
    float milky_way_core_radiance = 0.0F;
    float airglow_zenith_mag = 22.0F;
    float airglow_zenith_radiance = 0.0F;
    float zenith_sky_mag = 22.0F;
};

struct RuntimeEnvironmentDebugEvaluation {
    RuntimeCelestialFrame celestial{};
    RuntimeMoonlightFrame moonlight{};
    RuntimeWeatherState weather{};
    RuntimeWeatherSimState weather_sim{};
    RuntimeEnvironmentDebugSnapshot snapshot{};
    bool weather_overridden = false;
};

class RuntimeEnvironmentDebugController final {
public:
    RuntimeEnvironmentDebugController() = default;
    explicit RuntimeEnvironmentDebugController(const RuntimeAstronomySettings& base_astronomy) noexcept;

    [[nodiscard]] const RuntimeEnvironmentDebugState& state() const noexcept { return state_; }
    [[nodiscard]] bool active() const noexcept { return runtime_environment_debug_compiled && state_.active; }

    void reset(const RuntimeAstronomySettings& base_astronomy = {}) noexcept;

    // Deterministic per-frame advance using elapsed wall/frame seconds.
    void advance(double delta_seconds) noexcept;

    // Time controls
    void set_paused(bool paused) noexcept;
    void toggle_paused() noexcept;
    bool set_time_scale(double scale) noexcept;
    void cycle_time_scale_preset() noexcept;
    bool set_cycle_24h_period_seconds(double period_seconds) noexcept;
    bool set_unix_seconds(double unix_seconds) noexcept;
    bool set_utc_datetime(const UtcDateTime& dt) noexcept;
    bool set_time_of_day_hours(double hours) noexcept;
    bool step_seconds(double delta_seconds) noexcept;

    // Sun controls
    bool set_sun_override(float elevation_degrees, float azimuth_degrees) noexcept;
    void clear_sun_override() noexcept;

    // Moon controls
    bool set_moon_phase_override(float phase_0_to_1) noexcept;
    bool set_moon_direction_override(float elevation_degrees, float azimuth_degrees) noexcept;
    void clear_moon_overrides() noexcept;
    void step_moon_phase_preset() noexcept;

    // Camera orientation override (yaw = compass azimuth, 0 north/-Z, 180 south/+Z;
    // pitch = elevation, positive up). Does not activate the debug clock.
    bool set_camera_override(float yaw_degrees, float pitch_degrees) noexcept;
    void clear_camera_override() noexcept;
    [[nodiscard]] bool camera_override_enabled() const noexcept {
        return runtime_environment_debug_compiled && state_.camera_override_enabled;
    }
    [[nodiscard]] float camera_yaw_degrees() const noexcept { return state_.camera_yaw_degrees; }
    [[nodiscard]] float camera_pitch_degrees() const noexcept { return state_.camera_pitch_degrees; }

    // Bloom switch: false skips adding bloom to the HDR scene.
    void set_bloom_enabled(bool enabled) noexcept;
    [[nodiscard]] bool bloom_enabled() const noexcept {
        return !runtime_environment_debug_compiled || state_.bloom_enabled;
    }
    // Sky IBL / sky specular scale, 0 disables environment lighting.
    bool set_ibl_scale(float scale) noexcept;
    void clear_ibl_scale() noexcept;
    [[nodiscard]] float ibl_scale() const noexcept {
        return runtime_environment_debug_compiled ? state_.ibl_scale : 1.0F;
    }

    // Weather controls
    bool set_weather_preset(RuntimeWeatherPreset preset, double blend_seconds = 0.0) noexcept;
    void cycle_weather_preset() noexcept;
    bool apply_weather_parameters(const RuntimeWeatherParameterPatch& patch) noexcept;
    bool set_weather_cycle(bool enabled, double period_seconds = 120.0) noexcept;
    void toggle_weather_cycle() noexcept;
    void clear_weather_override() noexcept;
    bool set_weather_sim_seed(std::uint64_t seed) noexcept;
    bool set_weather_sim_coastal_factor(float coastal_factor) noexcept;
    void clear_weather_sim_overrides() noexcept;

    // Evaluate effective celestial, moonlight, weather, and compact snapshot.
    [[nodiscard]] RuntimeEnvironmentDebugEvaluation evaluate(
        const RuntimeAstronomySettings& base_astronomy,
        std::uint64_t world_ticks,
        const RuntimeWeatherState& fallback_weather,
        float camera_altitude_m = 0.0F,
        const RuntimeWeatherSimSettings& base_weather_sim = {},
        RuntimeWeatherSource fallback_source = RuntimeWeatherSource::runtime_api,
        bool simulate_when_no_override = false
    ) const noexcept;

    // Load initial debug state from VICE_DEBUG_* environment variables.
    // Returns true if any VICE_DEBUG_* override was parsed and activated.
    bool load_from_environment(
        const RuntimeAstronomySettings& base_astronomy,
        std::string* diagnostics = nullptr
    );

    // Apply a compact JSON command payload (shared by CLI, live dev session, and MCP).
    bool apply_command_json(
        std::string_view command_json,
        const RuntimeAstronomySettings& base_astronomy,
        std::string* diagnostics = nullptr
    );

private:
    void activate_from_base() noexcept;
    [[nodiscard]] RuntimeWeatherState current_weather_state() const noexcept;

    RuntimeAstronomySettings base_astronomy_{};
    RuntimeEnvironmentDebugState state_{};
    std::uint32_t scale_preset_index_ = 0U;
    std::uint32_t moon_preset_index_ = 0U;
};

[[nodiscard]] std::string serialize_environment_debug_snapshot_json(
    const RuntimeEnvironmentDebugSnapshot& snapshot
);

} // namespace vice::runtime
