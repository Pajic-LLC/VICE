#include <vice/runtime/weather_sim.hpp>
#include <vice/world/clock.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace vice::runtime {
namespace {

constexpr double pi = std::numbers::pi_v<double>;
constexpr double two_pi = 2.0 * pi;
constexpr double degrees_to_radians = pi / 180.0;
constexpr double seconds_per_day = 86'400.0;
constexpr double j2000_unix_seconds = 946'728'000.0; // 2000-01-01T12:00:00Z
constexpr double tropical_year_days = 365.2422;

[[nodiscard]] constexpr double clamp01(const double v) noexcept {
    return std::clamp(v, 0.0, 1.0);
}

[[nodiscard]] constexpr float clamp01f(const float v) noexcept {
    return std::clamp(v, 0.0F, 1.0F);
}

[[nodiscard]] double smoothstep(const double edge0, const double edge1, const double x) noexcept {
    if (edge1 <= edge0) {
        return x >= edge1 ? 1.0 : 0.0;
    }
    const double t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0 - 2.0 * t);
}

[[nodiscard]] constexpr double quintic(const double t) noexcept {
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

[[nodiscard]] std::uint64_t splitmix64(std::uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27U)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31U);
}

// Deterministic signed value in [-1, 1] for integer lattice coordinate k.
[[nodiscard]] double lattice_value(
    const std::int64_t k,
    const std::uint64_t seed,
    const std::uint64_t channel
) noexcept {
    const std::uint64_t h = splitmix64(
        static_cast<std::uint64_t>(k) ^
        splitmix64(seed ^ (channel * 0x517CC1B727220A95ULL))
    );
    // Use top 53 bits for exact double precision in [0, 1).
    const double u = static_cast<double>(h >> 11U) * (1.0 / 9007199254740992.0);
    return u * 2.0 - 1.0;
}

// C2-continuous 1D value noise in [-1, 1].
[[nodiscard]] double smooth_noise_1d(
    const double x,
    const std::uint64_t seed,
    const std::uint64_t channel
) noexcept {
    const double xf = std::floor(x);
    const auto k0 = static_cast<std::int64_t>(xf);
    const double frac = x - xf;
    const double u = quintic(frac);
    const double v0 = lattice_value(k0, seed, channel);
    const double v1 = lattice_value(k0 + 1, seed, channel);
    return v0 + (v1 - v0) * u;
}

[[nodiscard]] double lattice_value_2d(
    const std::int64_t x,
    const std::int64_t y,
    const std::uint64_t seed,
    const std::uint64_t channel
) noexcept {
    const std::uint64_t ux = static_cast<std::uint64_t>(x);
    const std::uint64_t uy = static_cast<std::uint64_t>(y);
    const std::uint64_t h = splitmix64(
        ux ^ splitmix64(uy + 0x9E3779B97F4A7C15ULL) ^
        splitmix64(seed ^ (channel * 0x517CC1B727220A95ULL))
    );
    const double u = static_cast<double>(h >> 11U) * (1.0 / 9007199254740992.0);
    return u * 2.0 - 1.0;
}

// C2-continuous, seeded 2D value noise. Advecting its coordinates over time
// creates coherent regional pressure/front fields rather than unrelated
// pointwise weather sequences at each latitude/longitude.
[[nodiscard]] double smooth_noise_2d(
    const double x,
    const double y,
    const std::uint64_t seed,
    const std::uint64_t channel
) noexcept {
    const double fx = std::floor(x);
    const double fy = std::floor(y);
    const auto x0 = static_cast<std::int64_t>(fx);
    const auto y0 = static_cast<std::int64_t>(fy);
    const double tx = quintic(x - fx);
    const double ty = quintic(y - fy);
    const double a = lattice_value_2d(x0, y0, seed, channel);
    const double b = lattice_value_2d(x0 + 1, y0, seed, channel);
    const double c = lattice_value_2d(x0, y0 + 1, seed, channel);
    const double d = lattice_value_2d(x0 + 1, y0 + 1, seed, channel);
    const double lower = a + (b - a) * tx;
    const double upper = c + (d - c) * tx;
    return lower + (upper - lower) * ty;
}

[[nodiscard]] double wrap_positive(double value, const double period) noexcept {
    value = std::fmod(value, period);
    return value < 0.0 ? value + period : value;
}

struct InstantMetrics {
    RuntimeWeatherSimState state{};
    double precipitation_mm_h = 0.0;
    double drying_rate_per_hour = 0.35;
};

[[nodiscard]] InstantMetrics evaluate_instant(
    const double unix_seconds,
    const double latitude_deg,
    const double longitude_deg,
    const double coastal,
    const std::uint64_t seed
) noexcept {
    const double lat = std::clamp(latitude_deg, -90.0, 90.0);
    const double lon = wrap_positive(longitude_deg + 180.0, 360.0) - 180.0;
    const double abs_lat = std::abs(lat);
    const double abs_lat_rad = abs_lat * degrees_to_radians;
    const double sin_abs_lat = std::sin(abs_lat_rad);

    // Continuous solar season angle: +1 at NH summer solstice (~June 21), -1 at NH winter solstice.
    const double days_since_j2000 = (unix_seconds - j2000_unix_seconds) / seconds_per_day;
    const double season_rad = two_pi * (days_since_j2000 - 172.0) / tropical_year_days;
    // Smooth hemisphere sign across equator so there is no step at lat == 0.
    const double hemi_sign = std::tanh(lat / 12.0);
    const double seasonal_warmth = std::cos(season_rad) * hemi_sign; // [-1, +1]

    // Continuous local solar time in [0, 24) hours.
    const double utc_hours = wrap_positive(unix_seconds, seconds_per_day) / 3600.0;
    const double local_hours = wrap_positive(utc_hours + lon / 15.0, 24.0);
    const double local_day_rad = two_pi * (local_hours / 24.0);

    // Spatial phase offset so different locations experience distinct synoptic timelines
    // while keeping nearby coordinates coherent.
    const double spatial_phase_days = (lon / 360.0) * 2.5 + (lat / 90.0) * 1.8;
    const double t_days = days_since_j2000 + spatial_phase_days;

    // A deterministic, advected regional field adds true two-dimensional
    // spatial coherence to the synoptic driver. Longitude is compressed by
    // cos(latitude), approximating local east-west distance while remaining
    // stable near the poles. Two scales represent broad pressure systems and
    // mesoscale frontal structure.
    const double east_west_degrees = lon * std::max(std::cos(lat * degrees_to_radians), 0.08);
    const double regional_pressure = smooth_noise_2d(
        east_west_degrees / 7.5 + t_days * 0.085,
        lat / 5.5 + t_days * 0.055,
        seed, 6U
    );
    const double regional_front = smooth_noise_2d(
        east_west_degrees / 2.4 + t_days * 0.31,
        lat / 1.9 + t_days * 0.22,
        seed, 7U
    );

    // Multi-scale synoptic waves (all C2 continuous):
    // 1) Primary synoptic pressure system (~4.2 day period)
    const double synoptic_primary = smooth_noise_1d(t_days / 4.2, seed, 1U);
    // 2) Secondary frontal passage (~1.6 day period)
    const double synoptic_front = smooth_noise_1d(t_days / 1.6, seed, 2U);
    // 3) Mesoscale cell / shower modulation (~5.5 hour period)
    const double mesoscale = smooth_noise_1d((t_days * 24.0) / 5.5, seed, 3U);
    // 4) Rare deep-storm envelope (~14 day period)
    const double deep_envelope = smooth_noise_1d(t_days / 14.0, seed, 4U);
    // 5) Leading cirrus wave (leads primary front by ~8 hours)
    const double leading_front = smooth_noise_1d((t_days + 0.33) / 1.6, seed, 2U);
    // 6) Smooth wind direction perturbation (~2.7 day period)
    const double wind_angle_wave = smooth_noise_1d(t_days / 2.7, seed, 5U);

    // Combined frontal index in [-1, +1]:
    // negative = high pressure ridge / fair skies, positive = low pressure trough / front.
    const double raw_frontal =
        0.48 * synoptic_primary +
        0.25 * synoptic_front +
        0.10 * mesoscale +
        0.12 * regional_pressure +
        0.10 * regional_front +
        0.18 * std::max(0.0, deep_envelope) * std::max(0.0, synoptic_primary);
    const double frontal_index = std::clamp(raw_frontal * 1.45, -1.0, 1.0);

    // Severe storm alignment when primary trough, front, and 14-day envelope reinforce.
    const double severe_alignment = clamp01(
        smoothstep(0.42, 0.88, synoptic_primary) *
        smoothstep(0.25, 0.78, synoptic_front) *
        smoothstep(0.25, 0.82, deep_envelope)
    );

    // Sea-level barometric pressure (hPa): ~978..1034 hPa.
    const double pressure_hpa = std::clamp(
        1013.25 - 22.0 * frontal_index - 14.0 * severe_alignment,
        965.0,
        1042.0
    );

    // Latitude + season + coastal baseline temperature (deg C).
    // Equator ~27.5 C, 25 deg ~23.5 C, 45 deg ~11.5 C, 75 deg ~-12 C.
    const double temp_mean_c = 28.0 - 44.0 * std::pow(sin_abs_lat, 2.3);
    const double temp_season_amp =
        (1.8 + 19.5 * std::pow(sin_abs_lat, 1.15)) * (1.28 - 0.56 * coastal);
    const double temp_diurnal_amp =
        (2.8 + 6.4 * (1.0 - 0.55 * coastal)) * std::cos(abs_lat_rad * 0.78);
    // Diurnal temperature peaks around 15:00 local solar time (cos shifted by 15h).
    const double diurnal_temp_wave = std::cos(local_day_rad - two_pi * (15.0 / 24.0));
    // Cloud/frontal damping slightly cools warm afternoons and insulates nights.
    const double front_temp_shift = -3.2 * std::max(0.0, frontal_index) + 1.4 * std::min(0.0, frontal_index);
    const double cloud_diurnal_damping = 1.0 - 0.42 * smoothstep(-0.1, 0.8, frontal_index);

    const double temperature_c = std::clamp(
        temp_mean_c +
        temp_season_amp * seasonal_warmth +
        temp_diurnal_amp * cloud_diurnal_damping * diurnal_temp_wave +
        front_temp_shift,
        -55.0,
        52.0
    );

    // Baseline relative humidity keyed on latitude, coastal factor, and season.
    const double itcz_moisture = 0.20 * std::exp(-std::pow(abs_lat / 14.0, 2.0));
    // Subtropical dry belt around 20-32 deg applies strongly to continental interiors,
    // while coastal subtropics (e.g. Miami) stay humid.
    const double subtropical_dry =
        std::exp(-std::pow((abs_lat - 25.5) / 10.0, 2.0)) * (1.0 - coastal);
    const double polar_dry = 0.14 * smoothstep(55.0, 82.0, abs_lat);
    const double warm_season_moisture =
        0.08 * seasonal_warmth * (abs_lat < 35.0 ? 1.0 : -0.35);
    const double rh_base = clamp01(
        0.54 + itcz_moisture + 0.22 * coastal - 0.36 * subtropical_dry - polar_dry + warm_season_moisture
    );

    // Diurnal RH peaks around dawn (~05:30 local) and dips in mid-afternoon (~15:30 local).
    const double diurnal_rh_wave = std::cos(local_day_rad - two_pi * (5.5 / 24.0));
    const double relative_humidity = std::clamp(
        rh_base + 0.18 * frontal_index + 0.09 * diurnal_rh_wave * (1.0 - 0.45 * coastal),
        0.10,
        0.99
    );

    // Afternoon convective instability (CAPE proxy):
    // Peaks ~15:30 local solar time when surface air is warm and humid,
    // suppressed under strong high-pressure subsidence ridges.
    const double afternoon_bell = std::pow(
        0.5 + 0.5 * std::cos(local_day_rad - two_pi * (15.5 / 24.0)),
        3.0
    );
    const double thermal_instability = smoothstep(14.0, 29.0, temperature_c);
    const double moisture_fuel = smoothstep(0.46, 0.78, relative_humidity);
    const double ridge_strength = 1.0 - smoothstep(-0.85, -0.25, frontal_index);
    const double ridge_suppression = 1.0 - 0.65 * ridge_strength;
    const double convective_boost = 0.78 + 0.22 * mesoscale;
    const double convective_instability = clamp01(
        afternoon_bell * thermal_instability * moisture_fuel * ridge_suppression * convective_boost +
        0.45 * smoothstep(0.35, 0.85, frontal_index) * thermal_instability * moisture_fuel
    );

    // Prevailing wind belts by latitude + synoptic pressure gradient acceleration:
    // Tropics (<30 deg): trade winds blowing east-to-west (~270 deg vector direction in VICE +X east, +Z south).
    // Mid-latitudes (30..60 deg): westerlies blowing west-to-east (~90 deg).
    // Polar (>60 deg): polar easterlies (~270 deg).
    const double midlat_band =
        smoothstep(24.0, 36.0, abs_lat) * (1.0 - smoothstep(56.0, 68.0, abs_lat));
    const double base_wind_u = (midlat_band * 2.0 - 1.0); // +1 east (+X), -1 west (-X)
    const double coriolis_v = (lat >= 0.0 ? 0.22 : -0.22) * (1.0 - midlat_band * 0.5);
    const double base_dir_rad = std::atan2(coriolis_v, base_wind_u);
    const double wind_dir_rad = base_dir_rad + wind_angle_wave * 0.62 +
        frontal_index * 0.40 + regional_front * 0.18;

    const double base_wind_speed =
        3.2 + 3.8 * coastal + 4.5 * midlat_band +
        11.5 * smoothstep(-0.15, 0.90, frontal_index) +
        2.8 * std::max(0.0, regional_pressure) +
        9.0 * convective_instability * smoothstep(0.45, 0.90, convective_instability) +
        14.0 * severe_alignment;
    const double wind_speed_m_s = std::clamp(base_wind_speed, 0.6, 48.0);
    const double wind_x = std::cos(wind_dir_rad) * wind_speed_m_s;
    const double wind_z = std::sin(wind_dir_rad) * wind_speed_m_s;
    const double wind_direction_deg = wrap_positive(wind_dir_rad / degrees_to_radians, 360.0);

    // Morning radiation/advection fog & low stratus:
    // Peaks around 05:45 local solar time when RH is high and winds are calm-to-moderate.
    const double dawn_bell = std::pow(
        0.5 + 0.5 * std::cos(local_day_rad - two_pi * (5.75 / 24.0)),
        4.0
    );
    const double calm_wind_factor = 1.0 - smoothstep(4.0, 11.5, wind_speed_m_s);
    const double fog_moisture = smoothstep(0.62, 0.88, relative_humidity);
    const double morning_fog = dawn_bell * calm_wind_factor * fog_moisture * (0.65 + 0.35 * coastal);
    const double frontal_mist = smoothstep(0.45, 0.95, frontal_index) * smoothstep(0.68, 0.92, relative_humidity) * 0.45;
    const double fog_density = clamp01(std::max(morning_fog, frontal_mist));

    // Five typed cloud layers (ADR 0049):
    // 0: Stratus (low sheet: fronts, overcast, morning fog/stratus)
    const double stratus_cov = clamp01(
        0.65 * smoothstep(0.10, 0.78, frontal_index) * smoothstep(0.45, 0.82, relative_humidity) +
        0.55 * fog_density +
        0.30 * severe_alignment
    );
    const double stratus_den = clamp01(
        stratus_cov * (0.42 + 0.38 * smoothstep(0.20, 0.85, frontal_index) + 0.20 * fog_density)
    );

    // 1: Stratocumulus (maritime/post-frontal broken deck)
    const double stratocumulus_cov = clamp01(
        0.22 * coastal * smoothstep(0.42, 0.75, relative_humidity) * (1.0 - 0.65 * ridge_strength) +
        0.58 * smoothstep(-0.15, 0.65, frontal_index) * smoothstep(0.42, 0.78, relative_humidity) +
        0.18 * (0.5 + 0.5 * mesoscale) * smoothstep(0.50, 0.82, relative_humidity)
    );
    const double stratocumulus_den = clamp01(
        stratocumulus_cov * (0.45 + 0.35 * smoothstep(0.0, 0.75, frontal_index))
    );

    // 2: Cumulus (fair-weather & building diurnal convection)
    const double daytime_heating = std::pow(
        0.5 + 0.5 * std::cos(local_day_rad - two_pi * (14.0 / 24.0)),
        1.6
    );
    const double tropical_baseline_cu =
        0.34 * std::exp(-std::pow(abs_lat / 20.0, 2.0)) *
        smoothstep(0.50, 0.78, relative_humidity) *
        (1.0 - 0.70 * ridge_strength);
    const double cumulus_cov = clamp01(
        tropical_baseline_cu +
        0.55 * daytime_heating * smoothstep(8.0, 24.0, temperature_c) * smoothstep(0.40, 0.75, relative_humidity) * ridge_suppression +
        0.30 * convective_instability
    );
    const double cumulus_den = clamp01(
        cumulus_cov * (0.52 + 0.36 * convective_instability)
    );

    // 3: Cumulonimbus (deep convective thunderstorms & severe storm cores)
    const double cb_cov = clamp01(
        0.88 * smoothstep(0.28, 0.76, convective_instability) +
        0.65 * smoothstep(0.45, 0.90, frontal_index) * smoothstep(6.0, 22.0, temperature_c) +
        0.75 * severe_alignment
    );
    const double cb_den = clamp01(
        cb_cov * (0.68 + 0.30 * std::max(convective_instability, severe_alignment))
    );

    // 4: Cirrus (high ice wisps leading approaching fronts + upper moisture)
    const double cirrus_cov = clamp01(
        0.16 * smoothstep(0.38, 0.75, relative_humidity) +
        0.48 * smoothstep(-0.05, 0.70, leading_front) +
        0.30 * smoothstep(0.20, 0.80, convective_instability)
    );
    const double cirrus_den = clamp01(cirrus_cov * 0.42);

    // Precipitation rate (mm/h): stratiform rain from fronts + convective downpours + severe storms.
    const double stratiform_precip =
        16.0 * smoothstep(0.34, 0.88, frontal_index) *
        smoothstep(0.64, 0.90, relative_humidity);
    const double convective_precip =
        48.0 * std::pow(smoothstep(0.40, 0.90, convective_instability), 1.6);
    const double severe_precip = 68.0 * severe_alignment;
    const double precipitation_mm_h = std::clamp(
        stratiform_precip + convective_precip + severe_precip,
        0.0,
        220.0
    );

    // Atmospheric turbidity [0, 1] feeding volumetric clouds, sky Mie scatter, and terrain haze.
    const double humidity_haze = 0.24 * smoothstep(0.45, 0.92, relative_humidity);
    const double storm_haze = 0.42 * smoothstep(0.25, 0.92, frontal_index);
    const double precip_haze = 0.38 * smoothstep(0.5, 45.0, precipitation_mm_h);
    const double fog_haze = 0.62 * fog_density;
    const double turbidity = std::clamp(
        0.04 + humidity_haze + storm_haze + precip_haze + fog_haze + 0.22 * severe_alignment,
        0.04,
        1.0
    );

    // Meteorological visibility (meters): ~40 km in crisp dry air down to ~250 m in dense fog/downpour.
    const double extinction =
        0.025 +
        3.6 * fog_density * fog_density +
        1.8 * smoothstep(0.5, 80.0, precipitation_mm_h) +
        0.35 * turbidity;
    const double visibility_m = std::clamp(1000.0 / extinction, 220.0, 40'000.0);

    // Build RuntimeWeatherState with realistic altitude bands and wind shear aloft.
    RuntimeWeatherState weather{};
    weather.layers[0] = RuntimeWeatherLayer{
        .type = RuntimeCloudType::stratus,
        .coverage = static_cast<float>(stratus_cov),
        .density = static_cast<float>(stratus_den),
        .base_altitude_m = static_cast<float>(340.0 + 260.0 * (1.0 - fog_density)),
        .top_altitude_m = static_cast<float>(1050.0 + 420.0 * (1.0 - 0.5 * fog_density)),
        .feature_size_m = 4'200.0F,
        .wind_x_m_s = static_cast<float>(wind_x * 0.85),
        .wind_y_m_s = 0.0F,
        .wind_z_m_s = static_cast<float>(wind_z * 0.85),
    };
    weather.layers[1] = RuntimeWeatherLayer{
        .type = RuntimeCloudType::stratocumulus,
        .coverage = static_cast<float>(stratocumulus_cov),
        .density = static_cast<float>(stratocumulus_den),
        .base_altitude_m = 1'100.0F,
        .top_altitude_m = 2'150.0F,
        .feature_size_m = 2'800.0F,
        .wind_x_m_s = static_cast<float>(wind_x),
        .wind_y_m_s = 0.0F,
        .wind_z_m_s = static_cast<float>(wind_z),
    };
    weather.layers[2] = RuntimeWeatherLayer{
        .type = RuntimeCloudType::cumulus,
        .coverage = static_cast<float>(cumulus_cov),
        .density = static_cast<float>(cumulus_den),
        .base_altitude_m = static_cast<float>(1250.0 + 350.0 * (1.0 - relative_humidity)),
        .top_altitude_m = static_cast<float>(2650.0 + 1150.0 * convective_instability),
        .feature_size_m = 1'850.0F,
        .wind_x_m_s = static_cast<float>(wind_x * 1.08),
        .wind_y_m_s = 0.0F,
        .wind_z_m_s = static_cast<float>(wind_z * 1.08),
    };
    weather.layers[3] = RuntimeWeatherLayer{
        .type = RuntimeCloudType::cumulonimbus,
        .coverage = static_cast<float>(cb_cov),
        .density = static_cast<float>(cb_den),
        .base_altitude_m = 1'350.0F,
        .top_altitude_m = static_cast<float>(9200.0 + 2800.0 * std::max(convective_instability, severe_alignment)),
        .feature_size_m = 2'400.0F,
        .wind_x_m_s = static_cast<float>(wind_x * 1.25),
        .wind_y_m_s = 0.0F,
        .wind_z_m_s = static_cast<float>(wind_z * 1.25),
    };
    weather.layers[4] = RuntimeWeatherLayer{
        .type = RuntimeCloudType::cirrus,
        .coverage = static_cast<float>(cirrus_cov),
        .density = static_cast<float>(cirrus_den),
        .base_altitude_m = 8'800.0F,
        .top_altitude_m = 10'600.0F,
        .feature_size_m = 7'500.0F,
        .wind_x_m_s = static_cast<float>(std::clamp(wind_x * 1.75, -110.0, 110.0)),
        .wind_y_m_s = 0.0F,
        .wind_z_m_s = static_cast<float>(std::clamp(wind_z * 1.75, -110.0, 110.0)),
    };
    weather.precipitation_mm_h = static_cast<float>(precipitation_mm_h);
    weather.turbidity = static_cast<float>(turbidity);

    // Classify qualitative weather regime for HUD, CLI, MCP, and telemetry.
    const double max_low_mid_cov = std::max({stratus_cov, stratocumulus_cov, cumulus_cov, cb_cov});
    RuntimeWeatherRegime regime = RuntimeWeatherRegime::fair;
    if (severe_alignment > 0.45 || precipitation_mm_h >= 55.0) {
        regime = RuntimeWeatherRegime::severe_storm;
    } else if (cb_cov >= 0.35 && precipitation_mm_h >= 6.0) {
        regime = RuntimeWeatherRegime::thunderstorm;
    } else if (precipitation_mm_h >= 1.2) {
        regime = RuntimeWeatherRegime::rain;
    } else if (fog_density >= 0.38) {
        regime = RuntimeWeatherRegime::morning_fog;
    } else if (max_low_mid_cov >= 0.68) {
        regime = RuntimeWeatherRegime::overcast;
    } else if (max_low_mid_cov >= 0.28) {
        regime = RuntimeWeatherRegime::partly_cloudy;
    } else if (max_low_mid_cov >= 0.12 || cirrus_cov >= 0.22) {
        regime = RuntimeWeatherRegime::fair;
    } else {
        regime = RuntimeWeatherRegime::clear;
    }

    // Surface drying rate per hour increases with warmth, wind, and lower humidity.
    const double drying_rate_per_hour = std::clamp(
        0.18 + 0.015 * std::max(0.0, temperature_c) + 0.025 * wind_speed_m_s + 0.45 * (1.0 - relative_humidity),
        0.12,
        1.6
    );

    RuntimeWeatherSimState out{};
    out.weather = weather;
    out.regime = regime;
    out.temperature_c = static_cast<float>(temperature_c);
    out.relative_humidity = clamp01f(static_cast<float>(relative_humidity));
    out.pressure_hpa = static_cast<float>(pressure_hpa);
    out.wind_speed_m_s = static_cast<float>(wind_speed_m_s);
    out.wind_direction_deg = static_cast<float>(wind_direction_deg);
    out.visibility_m = static_cast<float>(visibility_m);
    out.fog_density = clamp01f(static_cast<float>(fog_density));
    out.convective_instability = clamp01f(static_cast<float>(convective_instability));
    out.frontal_index = static_cast<float>(frontal_index);
    out.effective_coastal_factor = clamp01f(static_cast<float>(coastal));

    return InstantMetrics{
        .state = out,
        .precipitation_mm_h = precipitation_mm_h,
        .drying_rate_per_hour = drying_rate_per_hour,
    };
}

} // namespace

bool runtime_weather_sim_settings_valid(const RuntimeWeatherSimSettings& settings) noexcept {
    if (!std::isfinite(settings.coastal_factor)) {
        return false;
    }
    if (settings.coastal_factor >= 0.0F && settings.coastal_factor > 1.0F) {
        return false;
    }
    return true;
}

std::string_view weather_regime_name(const RuntimeWeatherRegime regime) noexcept {
    switch (regime) {
        case RuntimeWeatherRegime::clear: return "clear";
        case RuntimeWeatherRegime::fair: return "fair";
        case RuntimeWeatherRegime::partly_cloudy: return "partly_cloudy";
        case RuntimeWeatherRegime::morning_fog: return "morning_fog";
        case RuntimeWeatherRegime::overcast: return "overcast";
        case RuntimeWeatherRegime::rain: return "rain";
        case RuntimeWeatherRegime::thunderstorm: return "thunderstorm";
        case RuntimeWeatherRegime::severe_storm: return "severe_storm";
    }
    return "fair";
}

std::string_view weather_source_name(const RuntimeWeatherSource source) noexcept {
    switch (source) {
        case RuntimeWeatherSource::simulation: return "sim";
        case RuntimeWeatherSource::environment: return "env";
        case RuntimeWeatherSource::runtime_api: return "runtime";
        case RuntimeWeatherSource::debug_override: return "debug";
    }
    return "sim";
}

float runtime_weather_sim_effective_coastal_factor(
    const RuntimeWeatherSimSettings& settings,
    const double latitude_degrees,
    const double longitude_degrees
) noexcept {
    if (std::isfinite(settings.coastal_factor) &&
        settings.coastal_factor >= 0.0F && settings.coastal_factor <= 1.0F) {
        return settings.coastal_factor;
    }
    // Smooth deterministic maritime estimate when no explicit coastal factor is set.
    // Subtropical/tropical island & coastal belts (including Florida/Caribbean longitudes)
    // trend maritime; deep mid-latitude continental interiors trend lower.
    const double lat = std::clamp(latitude_degrees, -90.0, 90.0);
    const double lon = wrap_positive(longitude_degrees + 180.0, 360.0) - 180.0;
    const double lat_rad = lat * degrees_to_radians;
    const double lon_rad = lon * degrees_to_radians;
    const double wave = 0.5 + 0.5 * std::cos(lon_rad * 1.5 + 2.1) * std::cos(lat_rad * 1.2);
    const double tropical_oceanic = 0.16 * std::exp(-std::pow(std::abs(lat) / 30.0, 2.0));
    return clamp01f(static_cast<float>(0.38 + 0.34 * wave + tropical_oceanic));
}

RuntimeWeatherSimState evaluate_runtime_weather_sim_at_unix_seconds(
    const double unix_seconds,
    const RuntimeAstronomySettings& astronomy,
    const RuntimeWeatherSimSettings& settings
) noexcept {
    const double safe_unix = std::isfinite(unix_seconds)
        ? unix_seconds
        : astronomy.epoch_unix_seconds;
    const double lat = std::isfinite(astronomy.observer_latitude_degrees)
        ? std::clamp(astronomy.observer_latitude_degrees, -90.0, 90.0)
        : 0.0;
    const double lon = std::isfinite(astronomy.observer_longitude_degrees)
        ? astronomy.observer_longitude_degrees
        : 0.0;
    const double coastal = static_cast<double>(
        runtime_weather_sim_effective_coastal_factor(settings, lat, lon)
    );

    const InstantMetrics now = evaluate_instant(safe_unix, lat, lon, coastal, settings.seed);
    // Pure deterministic surface wetness from recent precipitation history with exponential drying.
    // Sampling at -0.5h, -1.0h, -2.0h keeps wetness C2-continuous under arbitrary time scrubbing.
    const InstantMetrics m30 = evaluate_instant(safe_unix - 1'800.0, lat, lon, coastal, settings.seed);
    const InstantMetrics m60 = evaluate_instant(safe_unix - 3'600.0, lat, lon, coastal, settings.seed);
    const InstantMetrics m120 = evaluate_instant(safe_unix - 7'200.0, lat, lon, coastal, settings.seed);

    const double k = now.drying_rate_per_hour;
    const double wet_accum =
        smoothstep(0.15, 8.0, now.precipitation_mm_h) * 1.00 +
        smoothstep(0.15, 8.0, m30.precipitation_mm_h) * std::exp(-0.5 * k) * 0.72 +
        smoothstep(0.15, 8.0, m60.precipitation_mm_h) * std::exp(-1.0 * k) * 0.48 +
        smoothstep(0.15, 8.0, m120.precipitation_mm_h) * std::exp(-2.0 * k) * 0.25 +
        now.state.fog_density * 0.18;

    RuntimeWeatherSimState result = now.state;
    result.surface_wetness = clamp01f(static_cast<float>(wet_accum));
    return result;
}

RuntimeWeatherSimState evaluate_runtime_weather_sim(
    const std::uint64_t world_ticks,
    const RuntimeAstronomySettings& astronomy,
    const RuntimeWeatherSimSettings& settings
) noexcept {
    const double elapsed_seconds =
        static_cast<double>(world_ticks) / static_cast<double>(world::world_ticks_per_second);
    return evaluate_runtime_weather_sim_at_unix_seconds(
        astronomy.epoch_unix_seconds + elapsed_seconds,
        astronomy,
        settings
    );
}

RuntimeWeatherTransition make_runtime_weather_sim_transition(
    const std::uint64_t start_ticks,
    const std::uint64_t duration_ticks,
    const RuntimeAstronomySettings& astronomy,
    const RuntimeWeatherSimSettings& settings
) noexcept {
    const RuntimeWeatherState from =
        evaluate_runtime_weather_sim(start_ticks, astronomy, settings).weather;
    if (duration_ticks == 0U) {
        return RuntimeWeatherTransition{
            .from = from,
            .to = from,
            .start_ticks = start_ticks,
            .duration_ticks = 0U,
            .enabled = false,
        };
    }
    const RuntimeWeatherState to =
        evaluate_runtime_weather_sim(start_ticks + duration_ticks, astronomy, settings).weather;
    return RuntimeWeatherTransition{
        .from = from,
        .to = to,
        .start_ticks = start_ticks,
        .duration_ticks = duration_ticks,
        .enabled = true,
    };
}

} // namespace vice::runtime
