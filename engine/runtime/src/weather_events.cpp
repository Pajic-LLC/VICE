#include <vice/runtime/weather_events.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vice::runtime {
namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double degrees_to_radians = pi / 180.0;
constexpr double earth_radius_m = 6'371'000.0;
constexpr double bucket_seconds = 300.0;
constexpr double max_event_age_seconds = 180.0;

[[nodiscard]] double clamp01(const double value) noexcept {
    return std::clamp(value, 0.0, 1.0);
}

[[nodiscard]] double smoothstep(
    const double edge0,
    const double edge1,
    const double value
) noexcept {
    const double t = clamp01((value - edge0) / (edge1 - edge0));
    return t * t * (3.0 - 2.0 * t);
}

[[nodiscard]] std::uint64_t splitmix64(std::uint64_t value) noexcept {
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

[[nodiscard]] double unit_random(const std::uint64_t value) noexcept {
    return static_cast<double>(splitmix64(value) >> 11U) *
        (1.0 / 9007199254740992.0);
}

[[nodiscard]] double wrap_longitude(double longitude) noexcept {
    longitude = std::fmod(longitude + 180.0, 360.0);
    if (longitude < 0.0) longitude += 360.0;
    return longitude - 180.0;
}

[[nodiscard]] double haversine_distance_m(
    const double latitude_a,
    const double longitude_a,
    const double latitude_b,
    const double longitude_b
) noexcept {
    const double lat_a = latitude_a * degrees_to_radians;
    const double lat_b = latitude_b * degrees_to_radians;
    const double dlat = (latitude_b - latitude_a) * degrees_to_radians;
    const double dlon = wrap_longitude(longitude_b - longitude_a) * degrees_to_radians;
    const double sin_lat = std::sin(dlat * 0.5);
    const double sin_lon = std::sin(dlon * 0.5);
    const double h = std::clamp(
        sin_lat * sin_lat + std::cos(lat_a) * std::cos(lat_b) * sin_lon * sin_lon,
        0.0, 1.0
    );
    return 2.0 * earth_radius_m * std::asin(std::sqrt(h));
}

struct CandidateEvent {
    bool valid = false;
    std::uint64_t id = 0U;
    double time_seconds = 0.0;
    double latitude = 0.0;
    double longitude = 0.0;
    double intensity = 0.0;
};

[[nodiscard]] CandidateEvent event_for_bucket(
    const std::int64_t bucket,
    const std::int64_t cell_x,
    const std::int64_t cell_y,
    const std::uint64_t seed,
    const double observer_latitude,
    const double observer_longitude,
    const double occurrence_probability,
    const double intensity
) noexcept {
    const std::uint64_t key = splitmix64(
        seed ^ static_cast<std::uint64_t>(bucket) ^
        splitmix64(static_cast<std::uint64_t>(cell_x)) ^
        splitmix64(static_cast<std::uint64_t>(cell_y) + 0xD1B54A32D192ED03ULL)
    );
    if (unit_random(key) >= occurrence_probability) return {};

    const double offset_seconds = unit_random(key ^ 0xA0761D6478BD642FULL) * bucket_seconds;
    const double latitude_jitter =
        (unit_random(key ^ 0xE7037ED1A0B428DBULL) - 0.5) * 0.5;
    const double longitude_jitter =
        (unit_random(key ^ 0x8EBC6AF09C88C6E3ULL) - 0.5) * 0.5;
    const double cell_latitude = (static_cast<double>(cell_y) + 0.5) * 0.5;
    const double cell_longitude = (static_cast<double>(cell_x) + 0.5) * 0.5;
    static_cast<void>(observer_latitude);
    static_cast<void>(observer_longitude);
    return {
        .valid = true,
        .id = key == 0U ? 1U : key,
        .time_seconds = static_cast<double>(bucket) * bucket_seconds + offset_seconds,
        .latitude = std::clamp(cell_latitude + latitude_jitter, -89.9, 89.9),
        .longitude = wrap_longitude(cell_longitude + longitude_jitter),
        .intensity = intensity * (0.72 + 0.28 * unit_random(key ^ 0x589965CC75374CC3ULL)),
    };
}

} // namespace

RuntimeStormFrame evaluate_runtime_storm_frame(
    const double unix_seconds,
    const double observer_latitude_degrees,
    const double observer_longitude_degrees,
    const RuntimeWeatherSimState& meteorology,
    const std::uint64_t seed
) noexcept {
    RuntimeStormFrame frame{};
    const bool valid_input = std::isfinite(unix_seconds) &&
        std::abs(unix_seconds) <= 1.0e13 &&
        std::isfinite(observer_latitude_degrees) &&
        std::isfinite(observer_longitude_degrees) &&
        observer_latitude_degrees >= -90.0 && observer_latitude_degrees <= 90.0 &&
        observer_longitude_degrees >= -180.0 && observer_longitude_degrees <= 180.0 &&
        std::isfinite(meteorology.convective_instability) &&
        std::isfinite(meteorology.weather.precipitation_mm_h);
    frame.valid = valid_input;
    if (!valid_input) return frame;

    double cumulonimbus_coverage = 0.0;
    double cumulonimbus_density = 0.0;
    for (const auto& layer : meteorology.weather.layers) {
        if (layer.type != RuntimeCloudType::cumulonimbus) continue;
        if (std::isfinite(layer.coverage)) cumulonimbus_coverage = std::clamp(
            static_cast<double>(layer.coverage), 0.0, 1.0
        );
        if (std::isfinite(layer.density)) cumulonimbus_density = std::clamp(
            static_cast<double>(layer.density), 0.0, 1.0
        );
        break;
    }

    const double convection = clamp01(meteorology.convective_instability);
    const double precipitation = std::max(
        static_cast<double>(meteorology.weather.precipitation_mm_h), 0.0
    );
    const double precipitation_intensity = smoothstep(1.0, 35.0, precipitation);
    const double cell_intensity = clamp01(
        0.62 * convection + 0.25 * cumulonimbus_coverage * cumulonimbus_density +
        0.13 * precipitation_intensity
    );
    frame.convective_intensity = static_cast<float>(cell_intensity);

    if (cell_intensity < 0.12) {
        frame.stage = RuntimeStormLifecycleStage::inactive;
    } else if (cumulonimbus_coverage >= 0.48 || precipitation >= 8.0) {
        frame.stage = RuntimeStormLifecycleStage::mature;
    } else if (cumulonimbus_coverage >= 0.22 && convection < 0.38) {
        frame.stage = RuntimeStormLifecycleStage::dissipating;
    } else {
        frame.stage = RuntimeStormLifecycleStage::developing;
    }

    frame.updraft_speed_m_s = static_cast<float>(2.0 + 38.0 * convection *
        (0.45 + 0.55 * cumulonimbus_coverage));
    frame.downdraft_speed_m_s = static_cast<float>(
        1.5 + 20.0 * precipitation_intensity * (0.35 + 0.65 * cumulonimbus_coverage)
    );
    frame.outflow_speed_m_s = static_cast<float>(
        std::min(28.0, 0.78 * frame.downdraft_speed_m_s +
            5.0 * precipitation_intensity)
    );
    const double lightning_rate = 24.0 * cell_intensity * cell_intensity *
        (0.25 + 0.75 * cumulonimbus_coverage);
    frame.lightning_rate_per_minute = static_cast<float>(lightning_rate);
    if (lightning_rate < 0.02) return frame;

    const double safe_time = unix_seconds;
    const auto current_bucket = static_cast<std::int64_t>(std::floor(safe_time / bucket_seconds));
    const auto cell_x = static_cast<std::int64_t>(std::floor(observer_longitude_degrees / 0.5));
    const auto cell_y = static_cast<std::int64_t>(std::floor(observer_latitude_degrees / 0.5));
    const double occurrence_probability = 1.0 - std::exp(-lightning_rate * 5.0 / 60.0);

    CandidateEvent latest{};
    // Keep recent strikes available long enough for delayed thunder. Looking
    // back three five-minute buckets covers the maximum thunder tail.
    for (std::int64_t back = 0; back < 3; ++back) {
        const CandidateEvent candidate = event_for_bucket(
            current_bucket - back, cell_x, cell_y, seed,
            observer_latitude_degrees, observer_longitude_degrees,
            occurrence_probability, cell_intensity
        );
        if (!candidate.valid) continue;
        const double age = safe_time - candidate.time_seconds;
        if (age < 0.0 || age > max_event_age_seconds) continue;
        if (!latest.valid || candidate.time_seconds > latest.time_seconds) latest = candidate;
    }
    if (!latest.valid) return frame;

    const double distance = haversine_distance_m(
        observer_latitude_degrees, observer_longitude_degrees,
        latest.latitude, latest.longitude
    );
    const double latitude_a = observer_latitude_degrees * degrees_to_radians;
    const double latitude_b = latest.latitude * degrees_to_radians;
    const double longitude_delta = wrap_longitude(
        latest.longitude - observer_longitude_degrees
    ) * degrees_to_radians;
    const double bearing_y = std::sin(longitude_delta) * std::cos(latitude_b);
    const double bearing_x = std::cos(latitude_a) * std::sin(latitude_b) -
        std::sin(latitude_a) * std::cos(latitude_b) * std::cos(longitude_delta);
    const double bearing = std::atan2(bearing_y, bearing_x);
    const double event_age = safe_time - latest.time_seconds;
    const double thunder_delay = distance / 343.0;
    const double thunder_age = event_age - thunder_delay;
    frame.lightning_event_id = latest.id;
    frame.strike_latitude_degrees = latest.latitude;
    frame.strike_longitude_degrees = latest.longitude;
    frame.strike_distance_m = static_cast<float>(distance);
    frame.strike_bearing_radians = static_cast<float>(bearing);
    frame.event_age_seconds = static_cast<float>(event_age);
    frame.flash_active = event_age <= 0.22;
    frame.flash_intensity = frame.flash_active
        ? static_cast<float>(latest.intensity * (0.72 + 0.28 *
            std::abs(std::sin(event_age * 91.0))))
        : 0.0F;
    frame.thunder_delay_seconds = static_cast<float>(thunder_delay);
    frame.thunder_age_seconds = static_cast<float>(thunder_age);
    if (thunder_age >= 0.0 && thunder_age <= 14.0) {
        const double decay = std::exp(-thunder_age / 5.5);
        const double distance_attenuation = 1.0 / (1.0 + distance / 12'000.0);
        frame.thunder_intensity = static_cast<float>(
            latest.intensity * decay * distance_attenuation
        );
    }
    return frame;
}

} // namespace vice::runtime
