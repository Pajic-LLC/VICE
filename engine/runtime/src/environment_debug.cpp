#include <vice/runtime/environment_debug.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/world/clock.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <locale>
#include <numbers>
#include <sstream>

namespace vice::runtime {
namespace {

constexpr double seconds_per_day = 86'400.0;
constexpr double pi = std::numbers::pi_v<double>;
constexpr double rad_to_deg = 180.0 / pi;

constexpr std::array<RuntimeWeatherPreset, 5U> weather_preset_cycle{
    RuntimeWeatherPreset::clear,
    RuntimeWeatherPreset::partly_cloudy,
    RuntimeWeatherPreset::overcast,
    RuntimeWeatherPreset::storm,
    RuntimeWeatherPreset::doomsday,
};

// Howard Hinnant's civil calendar algorithms (exact, proleptic Gregorian, TZ-free).
[[nodiscard]] std::int64_t days_from_civil(std::int32_t y, std::uint32_t m, std::uint32_t d) noexcept {
    y -= (m <= 2U) ? 1 : 0;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const std::uint32_t yoe = static_cast<std::uint32_t>(y - era * 400);
    const std::uint32_t doy = (153U * (m + (m > 2U ? static_cast<std::uint32_t>(-3) : 9U)) + 2U) / 5U + d - 1U;
    const std::uint32_t doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

void civil_from_days(std::int64_t z, std::int32_t& y, std::uint32_t& m, std::uint32_t& d) noexcept {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const std::uint64_t doe = static_cast<std::uint64_t>(z - era * 146097);
    const std::uint64_t yoe = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
    const std::int64_t y_tmp = static_cast<std::int64_t>(yoe) + era * 400;
    const std::uint64_t doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);
    const std::uint64_t mp = (5U * doy + 2U) / 153U;
    d = static_cast<std::uint32_t>(doy - (153U * mp + 2U) / 5U + 1U);
    m = static_cast<std::uint32_t>(mp < 10U ? mp + 3U : mp - 9U);
    y = static_cast<std::int32_t>(y_tmp + (m <= 2U ? 1 : 0));
}

[[nodiscard]] bool is_leap_year(const std::int32_t y) noexcept {
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

[[nodiscard]] std::uint32_t days_in_month(const std::int32_t y, const std::uint32_t m) noexcept {
    static constexpr std::array<std::uint32_t, 12U> days{31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U, 30U, 31U, 30U, 31U};
    if (m < 1U || m > 12U) return 0U;
    if (m == 2U && is_leap_year(y)) return 29U;
    return days[m - 1U];
}

[[nodiscard]] std::optional<std::uint64_t> parse_u64_sv(const std::string_view sv) noexcept {
    if (sv.empty()) return std::nullopt;
    std::uint64_t val = 0U;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) return std::nullopt;
    return val;
}

[[nodiscard]] std::optional<double> parse_double_sv(const std::string_view text) noexcept {
    if (text.empty()) return std::nullopt;
    std::string copy{text};
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str() || *end != '\0' || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] std::optional<std::int32_t> parse_int_sv(const std::string_view text) noexcept {
    if (text.empty()) return std::nullopt;
    std::int32_t value = 0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || ptr != text.data() + text.size()) return std::nullopt;
    return value;
}

[[nodiscard]] std::string_view trim_sv(std::string_view s) noexcept {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1U);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1U);
    return s;
}

[[nodiscard]] std::pair<float, float> elevation_azimuth_from_direction(const math::Vec3 dir) noexcept {
    const math::Vec3 n = math::normalize(dir);
    const float elev = static_cast<float>(std::asin(std::clamp(static_cast<double>(n.y), -1.0, 1.0)) * rad_to_deg);
    // +X = east, +Z = south => north = -Z
    double azim = std::atan2(static_cast<double>(n.x), static_cast<double>(-n.z)) * rad_to_deg;
    if (azim < 0.0) azim += 360.0;
    return {elev, static_cast<float>(azim)};
}

[[nodiscard]] float average_cloud_coverage(const RuntimeWeatherState& state) noexcept {
    float max_cov = 0.0F;
    for (const auto& layer : state.layers) {
        if (std::isfinite(layer.coverage)) {
            max_cov = std::max(max_cov, std::clamp(layer.coverage, 0.0F, 1.0F));
        }
    }
    return max_cov;
}

// Lightweight flat JSON object field extractors (no external JSON dependency).
[[nodiscard]] std::optional<std::string_view> find_json_field_raw(
    const std::string_view json,
    const std::string_view key
) noexcept {
    const std::string needle = "\"" + std::string{key} + "\"";
    std::size_t pos = 0U;
    while ((pos = json.find(needle, pos)) != std::string_view::npos) {
        pos += needle.size();
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
        if (pos >= json.size() || json[pos] != ':') continue;
        ++pos;
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
        if (pos >= json.size()) return std::nullopt;
        if (json[pos] == '"') {
            const std::size_t start = pos;
            ++pos;
            while (pos < json.size()) {
                if (json[pos] == '\\' && pos + 1U < json.size()) {
                    pos += 2U;
                    continue;
                }
                if (json[pos] == '"') {
                    return json.substr(start, pos - start + 1U);
                }
                ++pos;
            }
            return std::nullopt;
        }
        const std::size_t start = pos;
        while (pos < json.size() && json[pos] != ',' && json[pos] != '}' &&
               !std::isspace(static_cast<unsigned char>(json[pos]))) {
            ++pos;
        }
        return json.substr(start, pos - start);
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<std::string> json_string_field(
    const std::string_view json,
    const std::string_view key
) {
    const auto raw = find_json_field_raw(json, key);
    if (!raw || raw->size() < 2U || raw->front() != '"' || raw->back() != '"') return std::nullopt;
    return std::string{raw->substr(1U, raw->size() - 2U)};
}

[[nodiscard]] std::optional<double> json_number_field(
    const std::string_view json,
    const std::string_view key
) noexcept {
    const auto raw = find_json_field_raw(json, key);
    if (!raw) return std::nullopt;
    return parse_double_sv(*raw);
}

[[nodiscard]] std::optional<bool> json_bool_field(
    const std::string_view json,
    const std::string_view key
) noexcept {
    const auto raw = find_json_field_raw(json, key);
    if (!raw) return std::nullopt;
    if (*raw == "true") return true;
    if (*raw == "false") return false;
    return std::nullopt;
}

void set_diag(std::string* const diagnostics, const std::string_view message) {
    if (diagnostics != nullptr) *diagnostics = std::string{message};
}

} // namespace

UtcDateTime unix_seconds_to_utc(const double unix_seconds) noexcept {
    const double safe = std::isfinite(unix_seconds) ? unix_seconds : 1'735'732'800.0;
    const double day_floor = std::floor(safe / seconds_per_day);
    const std::int64_t days = static_cast<std::int64_t>(day_floor);
    double sod = safe - day_floor * seconds_per_day;
    if (sod < 0.0) sod = 0.0;
    if (sod >= seconds_per_day) sod = std::nextafter(seconds_per_day, 0.0);

    UtcDateTime dt{};
    civil_from_days(days, dt.year, dt.month, dt.day);
    dt.hour = static_cast<std::uint32_t>(std::floor(sod / 3600.0));
    sod -= static_cast<double>(dt.hour) * 3600.0;
    dt.minute = static_cast<std::uint32_t>(std::floor(sod / 60.0));
    dt.second = sod - static_cast<double>(dt.minute) * 60.0;
    return dt;
}

std::optional<double> utc_to_unix_seconds(const UtcDateTime& dt) noexcept {
    if (dt.month < 1U || dt.month > 12U) return std::nullopt;
    const std::uint32_t max_day = days_in_month(dt.year, dt.month);
    if (dt.day < 1U || dt.day > max_day) return std::nullopt;
    if (dt.hour > 23U || dt.minute > 59U || !std::isfinite(dt.second) || dt.second < 0.0 || dt.second >= 60.0) {
        return std::nullopt;
    }
    const std::int64_t days = days_from_civil(dt.year, dt.month, dt.day);
    return static_cast<double>(days) * seconds_per_day +
           static_cast<double>(dt.hour) * 3600.0 +
           static_cast<double>(dt.minute) * 60.0 +
           dt.second;
}

std::optional<double> parse_time_of_day_seconds(const std::string_view raw) noexcept {
    const std::string_view text = trim_sv(raw);
    const std::size_t colon1 = text.find(':');
    if (colon1 == std::string_view::npos) {
        const auto hours = parse_double_sv(text);
        if (!hours || *hours < 0.0 || *hours > 24.0) return std::nullopt;
        return (*hours == 24.0 ? 0.0 : *hours) * 3600.0;
    }
    const auto h = parse_int_sv(text.substr(0U, colon1));
    if (!h || *h < 0 || *h > 23) return std::nullopt;
    const std::string_view rest = text.substr(colon1 + 1U);
    const std::size_t colon2 = rest.find(':');
    if (colon2 == std::string_view::npos) {
        const auto m = parse_int_sv(rest);
        if (!m || *m < 0 || *m > 59) return std::nullopt;
        return static_cast<double>(*h) * 3600.0 + static_cast<double>(*m) * 60.0;
    }
    const auto m = parse_int_sv(rest.substr(0U, colon2));
    const auto s = parse_double_sv(rest.substr(colon2 + 1U));
    if (!m || *m < 0 || *m > 59 || !s || *s < 0.0 || *s >= 60.0) return std::nullopt;
    return static_cast<double>(*h) * 3600.0 + static_cast<double>(*m) * 60.0 + *s;
}

std::optional<double> parse_iso8601_utc(const std::string_view raw) noexcept {
    std::string_view text = trim_sv(raw);
    if (text.empty()) return std::nullopt;
    if (!text.empty() && (text.back() == 'Z' || text.back() == 'z')) {
        text.remove_suffix(1U);
    }
    const std::size_t sep = text.find_first_of("Tt ");
    if (sep == std::string_view::npos) {
        if (text.find('-') == std::string_view::npos) {
            return parse_double_sv(text);
        }
        const std::size_t d1 = text.find('-');
        const std::size_t d2 = (d1 == std::string_view::npos) ? std::string_view::npos : text.find('-', d1 + 1U);
        if (d1 == std::string_view::npos || d2 == std::string_view::npos) return std::nullopt;
        const auto y = parse_int_sv(text.substr(0U, d1));
        const auto mo = parse_int_sv(text.substr(d1 + 1U, d2 - d1 - 1U));
        const auto da = parse_int_sv(text.substr(d2 + 1U));
        if (!y || !mo || !da || *mo < 1 || *da < 1) return std::nullopt;
        return utc_to_unix_seconds(UtcDateTime{
            .year = *y,
            .month = static_cast<std::uint32_t>(*mo),
            .day = static_cast<std::uint32_t>(*da),
            .hour = 0U,
            .minute = 0U,
            .second = 0.0,
        });
    }
    const std::string_view date_part = text.substr(0U, sep);
    const std::string_view time_part = text.substr(sep + 1U);
    const std::size_t d1 = date_part.find('-');
    const std::size_t d2 = (d1 == std::string_view::npos) ? std::string_view::npos : date_part.find('-', d1 + 1U);
    if (d1 == std::string_view::npos || d2 == std::string_view::npos) return std::nullopt;
    const auto y = parse_int_sv(date_part.substr(0U, d1));
    const auto mo = parse_int_sv(date_part.substr(d1 + 1U, d2 - d1 - 1U));
    const auto da = parse_int_sv(date_part.substr(d2 + 1U));
    const auto tod = parse_time_of_day_seconds(time_part);
    if (!y || !mo || !da || !tod || *mo < 1 || *da < 1) return std::nullopt;
    const auto base = utc_to_unix_seconds(UtcDateTime{
        .year = *y,
        .month = static_cast<std::uint32_t>(*mo),
        .day = static_cast<std::uint32_t>(*da),
        .hour = 0U,
        .minute = 0U,
        .second = 0.0,
    });
    if (!base) return std::nullopt;
    return *base + *tod;
}

std::string format_iso8601_utc(const double unix_seconds) {
    const UtcDateTime dt = unix_seconds_to_utc(unix_seconds);
    char buffer[64]{};
    const int sec = static_cast<int>(std::floor(dt.second));
    std::snprintf(
        buffer, sizeof(buffer), "%04d-%02u-%02uT%02u:%02u:%02dZ",
        dt.year, dt.month, dt.day, dt.hour, dt.minute, std::clamp(sec, 0, 59)
    );
    return std::string{buffer};
}

std::optional<RuntimeWeatherPreset> parse_weather_preset_name(const std::string_view raw) noexcept {
    const std::string_view s = trim_sv(raw);
    if (s == "clear") return RuntimeWeatherPreset::clear;
    if (s == "partly_cloudy" || s == "partly-cloudy" || s == "partly") return RuntimeWeatherPreset::partly_cloudy;
    if (s == "overcast") return RuntimeWeatherPreset::overcast;
    if (s == "storm" || s == "rain") return RuntimeWeatherPreset::storm;
    if (s == "doomsday" || s == "doomsday_overcast") return RuntimeWeatherPreset::doomsday;
    return std::nullopt;
}

std::string_view weather_preset_name(const RuntimeWeatherPreset preset) noexcept {
    switch (preset) {
    case RuntimeWeatherPreset::clear: return "clear";
    case RuntimeWeatherPreset::partly_cloudy: return "partly_cloudy";
    case RuntimeWeatherPreset::overcast: return "overcast";
    case RuntimeWeatherPreset::storm: return "storm";
    case RuntimeWeatherPreset::doomsday: return "doomsday";
    }
    return "partly_cloudy";
}

RuntimeEnvironmentDebugController::RuntimeEnvironmentDebugController(
    const RuntimeAstronomySettings& base_astronomy
) noexcept
    : base_astronomy_(base_astronomy) {
    state_.base_unix_seconds = base_astronomy.epoch_unix_seconds;
}

void RuntimeEnvironmentDebugController::activate_from_base() noexcept {
    if (!state_.active) {
        state_.active = true;
        state_.base_unix_seconds = base_astronomy_.epoch_unix_seconds;
        state_.elapsed_simulated_seconds = 0.0;
    }
}

void RuntimeEnvironmentDebugController::reset(const RuntimeAstronomySettings& base_astronomy) noexcept {
    base_astronomy_ = base_astronomy;
    state_ = RuntimeEnvironmentDebugState{};
    state_.base_unix_seconds = base_astronomy.epoch_unix_seconds;
    scale_preset_index_ = 0U;
    moon_preset_index_ = 0U;
}

void RuntimeEnvironmentDebugController::advance(const double delta_seconds) noexcept {
    if constexpr (!runtime_environment_debug_compiled) {
        (void)delta_seconds;
        return;
    }
    if (!state_.active || !std::isfinite(delta_seconds) || delta_seconds <= 0.0) return;

    if (!state_.paused) {
        const double rate = state_.cycle_24h_period_seconds > 0.0
            ? (seconds_per_day / state_.cycle_24h_period_seconds)
            : state_.time_scale;
        state_.elapsed_simulated_seconds += delta_seconds * rate;
    }

    if (state_.weather_blend_active) {
        state_.weather_blend_elapsed_seconds += delta_seconds;
        if (state_.weather_blend_duration_seconds <= 0.0 ||
            state_.weather_blend_elapsed_seconds >= state_.weather_blend_duration_seconds) {
            state_.weather_state = state_.weather_blend_to;
            state_.weather_blend_active = false;
            state_.weather_blend_elapsed_seconds = 0.0;
            state_.weather_blend_duration_seconds = 0.0;
        } else {
            const float t = static_cast<float>(std::clamp(
                state_.weather_blend_elapsed_seconds / state_.weather_blend_duration_seconds, 0.0, 1.0
            ));
            state_.weather_state = runtime_weather_interpolate(
                state_.weather_blend_from, state_.weather_blend_to, t
            );
        }
    }

    if (state_.weather_cycle_enabled && state_.weather_cycle_period_seconds > 0.0) {
        state_.weather_cycle_elapsed_seconds = std::fmod(
            state_.weather_cycle_elapsed_seconds + delta_seconds,
            state_.weather_cycle_period_seconds
        );
    }
}

void RuntimeEnvironmentDebugController::set_paused(const bool paused) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)paused; return; }
    activate_from_base();
    state_.paused = paused;
}

void RuntimeEnvironmentDebugController::toggle_paused() noexcept {
    set_paused(!state_.paused);
}

bool RuntimeEnvironmentDebugController::set_time_scale(const double scale) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)scale; return false; }
    if (!std::isfinite(scale) || scale < 0.0 || scale > 86'400.0) return false;
    activate_from_base();
    state_.time_scale = scale;
    state_.cycle_24h_period_seconds = 0.0;
    return true;
}

void RuntimeEnvironmentDebugController::cycle_time_scale_preset() noexcept {
    if constexpr (!runtime_environment_debug_compiled) return;
    activate_from_base();
    scale_preset_index_ = (scale_preset_index_ + 1U) % 5U;
    switch (scale_preset_index_) {
    case 0U: state_.time_scale = 1.0; state_.cycle_24h_period_seconds = 0.0; break;
    case 1U: state_.time_scale = 60.0; state_.cycle_24h_period_seconds = 0.0; break;
    case 2U: state_.time_scale = 600.0; state_.cycle_24h_period_seconds = 0.0; break;
    case 3U: state_.time_scale = 3600.0; state_.cycle_24h_period_seconds = 0.0; break;
    case 4U: state_.cycle_24h_period_seconds = 60.0; break;
    default: break;
    }
}

bool RuntimeEnvironmentDebugController::set_cycle_24h_period_seconds(const double period_seconds) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)period_seconds; return false; }
    if (!std::isfinite(period_seconds) || period_seconds < 0.0) return false;
    activate_from_base();
    state_.cycle_24h_period_seconds = period_seconds;
    return true;
}

bool RuntimeEnvironmentDebugController::set_unix_seconds(const double unix_seconds) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)unix_seconds; return false; }
    if (!std::isfinite(unix_seconds) || std::abs(unix_seconds) > 1.0e13) return false;
    activate_from_base();
    state_.base_unix_seconds = unix_seconds;
    state_.elapsed_simulated_seconds = 0.0;
    return true;
}

bool RuntimeEnvironmentDebugController::set_utc_datetime(const UtcDateTime& dt) noexcept {
    const auto unix_s = utc_to_unix_seconds(dt);
    if (!unix_s) return false;
    return set_unix_seconds(*unix_s);
}

bool RuntimeEnvironmentDebugController::set_time_of_day_hours(const double hours) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)hours; return false; }
    if (!std::isfinite(hours) || hours < 0.0 || hours > 24.0) return false;
    activate_from_base();
    const double current = state_.base_unix_seconds + state_.elapsed_simulated_seconds;
    const double day_start = std::floor(current / seconds_per_day) * seconds_per_day;
    const double wrapped_hours = (hours == 24.0) ? 0.0 : hours;
    state_.base_unix_seconds = day_start + wrapped_hours * 3600.0;
    state_.elapsed_simulated_seconds = 0.0;
    return true;
}

bool RuntimeEnvironmentDebugController::step_seconds(const double delta_seconds) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)delta_seconds; return false; }
    if (!std::isfinite(delta_seconds)) return false;
    activate_from_base();
    state_.elapsed_simulated_seconds += delta_seconds;
    return true;
}

bool RuntimeEnvironmentDebugController::set_sun_override(
    const float elevation_degrees,
    const float azimuth_degrees
) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)elevation_degrees; (void)azimuth_degrees; return false; }
    if (!std::isfinite(elevation_degrees) || !std::isfinite(azimuth_degrees)) return false;
    activate_from_base();
    state_.sun_override_enabled = true;
    state_.sun_elevation_degrees = std::clamp(elevation_degrees, -90.0F, 90.0F);
    float az = std::fmod(azimuth_degrees, 360.0F);
    if (az < 0.0F) az += 360.0F;
    state_.sun_azimuth_degrees = az;
    return true;
}

void RuntimeEnvironmentDebugController::clear_sun_override() noexcept {
    state_.sun_override_enabled = false;
}

bool RuntimeEnvironmentDebugController::set_moon_phase_override(const float phase_0_to_1) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)phase_0_to_1; return false; }
    if (!std::isfinite(phase_0_to_1)) return false;
    activate_from_base();
    float p = std::fmod(phase_0_to_1, 1.0F);
    if (p < 0.0F) p += 1.0F;
    state_.moon_phase_override = p;
    return true;
}

bool RuntimeEnvironmentDebugController::set_moon_direction_override(
    const float elevation_degrees,
    const float azimuth_degrees
) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)elevation_degrees; (void)azimuth_degrees; return false; }
    if (!std::isfinite(elevation_degrees) || !std::isfinite(azimuth_degrees)) return false;
    activate_from_base();
    state_.moon_direction_override_enabled = true;
    state_.moon_elevation_degrees = std::clamp(elevation_degrees, -90.0F, 90.0F);
    float az = std::fmod(azimuth_degrees, 360.0F);
    if (az < 0.0F) az += 360.0F;
    state_.moon_azimuth_degrees = az;
    return true;
}

void RuntimeEnvironmentDebugController::clear_moon_overrides() noexcept {
    state_.moon_phase_override.reset();
    state_.moon_direction_override_enabled = false;
    moon_preset_index_ = 0U;
}

void RuntimeEnvironmentDebugController::step_moon_phase_preset() noexcept {
    if constexpr (!runtime_environment_debug_compiled) return;
    activate_from_base();
    moon_preset_index_ = (moon_preset_index_ + 1U) % 9U;
    if (moon_preset_index_ == 0U) {
        state_.moon_phase_override.reset();
    } else {
        state_.moon_phase_override = static_cast<float>(moon_preset_index_ - 1U) * 0.125F;
    }
}

bool RuntimeEnvironmentDebugController::set_weather_preset(
    const RuntimeWeatherPreset preset,
    const double blend_seconds
) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)preset; (void)blend_seconds; return false; }
    if (!std::isfinite(blend_seconds) || blend_seconds < 0.0) return false;
    activate_from_base();
    const RuntimeWeatherState current = current_weather_state();
    const RuntimeWeatherState target = runtime_weather_preset(preset);
    state_.weather_override_enabled = true;
    state_.weather_cycle_enabled = false;
    state_.weather_preset = preset;
    if (blend_seconds > 0.0) {
        state_.weather_blend_from = current;
        state_.weather_blend_to = target;
        state_.weather_blend_elapsed_seconds = 0.0;
        state_.weather_blend_duration_seconds = blend_seconds;
        state_.weather_blend_active = true;
    } else {
        state_.weather_state = target;
        state_.weather_blend_active = false;
    }
    return true;
}

void RuntimeEnvironmentDebugController::cycle_weather_preset() noexcept {
    if constexpr (!runtime_environment_debug_compiled) return;
    const std::size_t current_idx = static_cast<std::size_t>(state_.weather_preset);
    const auto next = weather_preset_cycle[(current_idx + 1U) % weather_preset_cycle.size()];
    (void)set_weather_preset(next, 0.0);
}

bool RuntimeEnvironmentDebugController::apply_weather_parameters(
    const RuntimeWeatherParameterPatch& patch
) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)patch; return false; }
    activate_from_base();
    RuntimeWeatherState next = current_weather_state();
    if (patch.coverage) {
        if (!std::isfinite(*patch.coverage) || *patch.coverage < 0.0F || *patch.coverage > 1.0F) return false;
        for (auto& layer : next.layers) layer.coverage = *patch.coverage;
    }
    if (patch.density) {
        if (!std::isfinite(*patch.density) || *patch.density < 0.0F || *patch.density > 1.0F) return false;
        for (auto& layer : next.layers) layer.density = *patch.density;
    }
    if (patch.precipitation_mm_h) {
        if (!std::isfinite(*patch.precipitation_mm_h) || *patch.precipitation_mm_h < 0.0F) return false;
        next.precipitation_mm_h = *patch.precipitation_mm_h;
    }
    if (patch.turbidity) {
        if (!std::isfinite(*patch.turbidity) || *patch.turbidity < 0.0F) return false;
        next.turbidity = *patch.turbidity;
    }
    if (patch.wind_x_m_s) {
        if (!std::isfinite(*patch.wind_x_m_s)) return false;
        for (auto& layer : next.layers) layer.wind_x_m_s = *patch.wind_x_m_s;
    }
    if (patch.wind_z_m_s) {
        if (!std::isfinite(*patch.wind_z_m_s)) return false;
        for (auto& layer : next.layers) layer.wind_z_m_s = *patch.wind_z_m_s;
    }
    if (!runtime_weather_state_valid(next)) return false;
    state_.weather_override_enabled = true;
    state_.weather_blend_active = false;
    state_.weather_cycle_enabled = false;
    state_.weather_state = next;
    return true;
}

bool RuntimeEnvironmentDebugController::set_weather_cycle(
    const bool enabled,
    const double period_seconds
) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)enabled; (void)period_seconds; return false; }
    if (!std::isfinite(period_seconds) || (enabled && period_seconds <= 0.0)) return false;
    activate_from_base();
    state_.weather_override_enabled = enabled || state_.weather_override_enabled;
    state_.weather_cycle_enabled = enabled;
    if (period_seconds > 0.0) state_.weather_cycle_period_seconds = period_seconds;
    state_.weather_blend_active = false;
    return true;
}

void RuntimeEnvironmentDebugController::toggle_weather_cycle() noexcept {
    (void)set_weather_cycle(!state_.weather_cycle_enabled, state_.weather_cycle_period_seconds);
}

void RuntimeEnvironmentDebugController::clear_weather_override() noexcept {
    state_.weather_override_enabled = false;
    state_.weather_blend_active = false;
    state_.weather_cycle_enabled = false;
}

bool RuntimeEnvironmentDebugController::set_weather_sim_seed(const std::uint64_t seed) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)seed; return false; }
    activate_from_base();
    state_.weather_sim_seed_override = seed;
    return true;
}

bool RuntimeEnvironmentDebugController::set_weather_sim_coastal_factor(const float coastal_factor) noexcept {
    if constexpr (!runtime_environment_debug_compiled) { (void)coastal_factor; return false; }
    if (!std::isfinite(coastal_factor) || (coastal_factor >= 0.0F && coastal_factor > 1.0F)) {
        return false;
    }
    activate_from_base();
    state_.weather_sim_coastal_override = coastal_factor;
    return true;
}

void RuntimeEnvironmentDebugController::clear_weather_sim_overrides() noexcept {
    state_.weather_sim_seed_override.reset();
    state_.weather_sim_coastal_override.reset();
}

RuntimeWeatherState RuntimeEnvironmentDebugController::current_weather_state() const noexcept {
    if (state_.weather_cycle_enabled && state_.weather_cycle_period_seconds > 0.0) {
        const double normalized = std::fmod(
            std::max(state_.weather_cycle_elapsed_seconds, 0.0),
            state_.weather_cycle_period_seconds
        ) / state_.weather_cycle_period_seconds;
        const double scaled = normalized * static_cast<double>(weather_preset_cycle.size());
        const std::size_t idx0 = static_cast<std::size_t>(std::floor(scaled)) % weather_preset_cycle.size();
        const std::size_t idx1 = (idx0 + 1U) % weather_preset_cycle.size();
        const float blend = static_cast<float>(scaled - std::floor(scaled));
        return runtime_weather_interpolate(
            runtime_weather_preset(weather_preset_cycle[idx0]),
            runtime_weather_preset(weather_preset_cycle[idx1]),
            blend
        );
    }
    return state_.weather_state;
}

RuntimeEnvironmentDebugEvaluation RuntimeEnvironmentDebugController::evaluate(
    const RuntimeAstronomySettings& base_astronomy,
    const std::uint64_t world_ticks,
    const RuntimeWeatherState& fallback_weather,
    const float camera_altitude_m,
    const RuntimeWeatherSimSettings& base_weather_sim,
    const RuntimeWeatherSource fallback_source,
    const bool simulate_when_no_override
) const noexcept {
    RuntimeEnvironmentDebugEvaluation eval{};
    const RuntimeAstronomySettings valid_base = runtime_astronomy_settings_valid(base_astronomy)
        ? base_astronomy : RuntimeAstronomySettings{};

    double effective_unix = valid_base.epoch_unix_seconds +
        static_cast<double>(world_ticks) / static_cast<double>(world::world_ticks_per_second);

    if (active()) {
        effective_unix = state_.base_unix_seconds + state_.elapsed_simulated_seconds;
        RuntimeAstronomySettings eval_settings = valid_base;
        eval_settings.epoch_unix_seconds = effective_unix;
        eval.celestial = evaluate_runtime_celestial_frame(0U, eval_settings, camera_altitude_m);

        if (state_.sun_override_enabled) {
            eval.celestial.sun_direction = runtime_direction_from_elevation_azimuth_degrees(
                state_.sun_elevation_degrees, state_.sun_azimuth_degrees
            );
            eval.celestial.sun_altitude_radians = static_cast<float>(std::asin(
                std::clamp(static_cast<double>(eval.celestial.sun_direction.y), -1.0, 1.0)
            ));
        }

        if (state_.moon_direction_override_enabled) {
            eval.celestial.moon_direction = runtime_direction_from_elevation_azimuth_degrees(
                state_.moon_elevation_degrees, state_.moon_azimuth_degrees
            );
            eval.celestial.moon_altitude_radians = static_cast<float>(std::asin(
                std::clamp(static_cast<double>(eval.celestial.moon_direction.y), -1.0, 1.0)
            ));
        }

        if (state_.moon_phase_override) {
            eval.celestial.moon_phase = *state_.moon_phase_override;
            eval.celestial.moon_illumination = runtime_moon_illumination_from_phase(*state_.moon_phase_override);
        }

        if (state_.weather_override_enabled) {
            eval.weather = current_weather_state();
            eval.weather_overridden = true;
        } else {
            eval.weather = fallback_weather;
            eval.weather_overridden = false;
        }
    } else {
        eval.celestial = evaluate_runtime_celestial_frame(world_ticks, valid_base, camera_altitude_m);
        eval.weather = fallback_weather;
        eval.weather_overridden = false;
    }

    RuntimeWeatherSimSettings effective_sim = runtime_weather_sim_settings_valid(base_weather_sim)
        ? base_weather_sim : RuntimeWeatherSimSettings{};
    if (active()) {
        if (state_.weather_sim_seed_override) {
            effective_sim.seed = *state_.weather_sim_seed_override;
        }
        if (state_.weather_sim_coastal_override) {
            effective_sim.coastal_factor = *state_.weather_sim_coastal_override;
        }
    }
    eval.weather_sim = evaluate_runtime_weather_sim_at_unix_seconds(
        effective_unix, valid_base, effective_sim
    );

    RuntimeWeatherSource effective_source = fallback_source;
    if (eval.weather_overridden) {
        effective_source = RuntimeWeatherSource::debug_override;
    } else if (simulate_when_no_override && effective_sim.enabled &&
               fallback_source == RuntimeWeatherSource::simulation) {
        eval.weather = eval.weather_sim.weather;
        effective_source = RuntimeWeatherSource::simulation;
    }

    RuntimeAtmosphereSettings atmo_settings;
    atmo_settings.planetary_radius_m = static_cast<float>(valid_base.planetary_radius_m);
    atmo_settings.rayleigh_scale_height_m = static_cast<float>(valid_base.atmospheric_scale_height_m);
    const float horizon_dip = runtime_atmosphere_horizon_dip(camera_altitude_m, atmo_settings);
    const float direct_tx = runtime_weather_sun_transmittance(eval.weather);
    const float sky_ambient = runtime_weather_sky_ambient_factor(eval.weather);
    eval.moonlight = evaluate_runtime_moonlight(eval.celestial, horizon_dip, direct_tx, sky_ambient);

    const auto [sun_elev, sun_azim] = elevation_azimuth_from_direction(eval.celestial.sun_direction);
    const auto [moon_elev, moon_azim] = elevation_azimuth_from_direction(eval.celestial.moon_direction);
    const UtcDateTime dt = unix_seconds_to_utc(effective_unix);

    eval.snapshot = RuntimeEnvironmentDebugSnapshot{
        .active = active(),
        .paused = active() && state_.paused,
        .unix_seconds = effective_unix,
        .utc_iso8601 = format_iso8601_utc(effective_unix),
        .time_of_day_hours = dt.time_of_day_hours(),
        .time_scale = active() ? state_.time_scale : 1.0,
        .cycle_24h_period_seconds = active() ? state_.cycle_24h_period_seconds : 0.0,
        .sun_override = active() && state_.sun_override_enabled,
        .sun_elevation_degrees = sun_elev,
        .sun_azimuth_degrees = sun_azim,
        .sun_direction = eval.celestial.sun_direction,
        .moon_phase_override = active() && state_.moon_phase_override.has_value(),
        .moon_direction_override = active() && state_.moon_direction_override_enabled,
        .moon_phase = eval.celestial.moon_phase,
        .moon_illumination = eval.celestial.moon_illumination,
        .moon_elevation_degrees = moon_elev,
        .moon_azimuth_degrees = moon_azim,
        .moon_direct_intensity = eval.moonlight.direct_intensity,
        .moon_ambient_intensity = eval.moonlight.ambient_intensity,
        .moon_direction = eval.celestial.moon_direction,
        .weather_override = active() && state_.weather_override_enabled,
        .weather_cycle = active() && state_.weather_cycle_enabled,
        .weather_cycle_period_seconds = active() && state_.weather_cycle_enabled ? state_.weather_cycle_period_seconds : 0.0,
        .weather_preset = state_.weather_preset,
        .cloud_coverage = average_cloud_coverage(eval.weather),
        .precipitation_mm_h = eval.weather.precipitation_mm_h,
        .turbidity = eval.weather.turbidity,
        .weather_source = effective_source,
        .weather_sim_seed = effective_sim.seed,
        .weather_sim_coastal_factor = eval.weather_sim.effective_coastal_factor,
        .weather_regime = eval.weather_sim.regime,
        .temperature_c = eval.weather_sim.temperature_c,
        .relative_humidity = eval.weather_sim.relative_humidity,
        .pressure_hpa = eval.weather_sim.pressure_hpa,
        .wind_speed_m_s = eval.weather_sim.wind_speed_m_s,
        .wind_direction_deg = eval.weather_sim.wind_direction_deg,
        .visibility_m = eval.weather_sim.visibility_m,
        .fog_density = eval.weather_sim.fog_density,
        .surface_wetness = eval.weather_sim.surface_wetness,
    };
    {
        const RuntimePlanetsFrame planets = evaluate_runtime_planets(eval.celestial);
        for (std::size_t i = 0; i < solar_system_planet_count; ++i) {
            const RuntimePlanetState& planet = planets.planets[i];
            const auto [elev, azim] = elevation_azimuth_from_direction(planet.local_direction);
            eval.snapshot.planets[i] = RuntimeEnvironmentDebugPlanet{
                .altitude_degrees = elev,
                .azimuth_degrees = azim,
                .apparent_magnitude = planet.apparent_magnitude,
                .ra_degrees = planet.ra_radians * static_cast<float>(rad_to_deg),
                .dec_degrees = planet.dec_radians * static_cast<float>(rad_to_deg),
            };
        }
    }
    {
        const RuntimeGalacticHorizontal gc = evaluate_galactic_center(eval.celestial);
        eval.snapshot.galactic_center_altitude_degrees = gc.altitude_degrees;
        eval.snapshot.galactic_center_azimuth_degrees = gc.azimuth_degrees;
        const RuntimeNightSkyBrightness night_sky = evaluate_night_sky_brightness(
            eval.celestial, eval.moonlight.ambient_intensity
        );
        eval.snapshot.milky_way_factor = night_sky.milky_way_factor;
        eval.snapshot.milky_way_core_radiance = night_sky.milky_way_core_radiance;
        eval.snapshot.airglow_zenith_mag = night_sky.airglow_zenith_mag;
        eval.snapshot.airglow_zenith_radiance = night_sky.airglow_zenith_radiance;
        eval.snapshot.zenith_sky_mag = night_sky.zenith_sky_mag;
    }
    return eval;
}

bool RuntimeEnvironmentDebugController::set_camera_override(
    const float yaw_degrees,
    const float pitch_degrees
) noexcept {
    if constexpr (!runtime_environment_debug_compiled) {
        (void)yaw_degrees;
        (void)pitch_degrees;
        return false;
    }
    if (!std::isfinite(yaw_degrees) || !std::isfinite(pitch_degrees) ||
        pitch_degrees < -90.0F || pitch_degrees > 90.0F) {
        return false;
    }
    float yaw = std::fmod(yaw_degrees, 360.0F);
    if (yaw < 0.0F) yaw += 360.0F;
    state_.camera_override_enabled = true;
    state_.camera_yaw_degrees = yaw;
    state_.camera_pitch_degrees = pitch_degrees;
    return true;
}

void RuntimeEnvironmentDebugController::clear_camera_override() noexcept {
    state_.camera_override_enabled = false;
}

void RuntimeEnvironmentDebugController::set_bloom_enabled(const bool enabled) noexcept {
    if constexpr (!runtime_environment_debug_compiled) {
        (void)enabled;
        return;
    }
    state_.bloom_enabled = enabled;
}

bool RuntimeEnvironmentDebugController::set_ibl_scale(const float scale) noexcept {
    if constexpr (!runtime_environment_debug_compiled) {
        (void)scale;
        return false;
    }
    if (!std::isfinite(scale) || scale < 0.0F || scale > 16.0F) return false;
    state_.ibl_scale = scale;
    return true;
}

void RuntimeEnvironmentDebugController::clear_ibl_scale() noexcept {
    state_.ibl_scale = 1.0F;
}

bool RuntimeEnvironmentDebugController::load_from_environment(
    const RuntimeAstronomySettings& base_astronomy,
    std::string* const diagnostics
) {
    if constexpr (!runtime_environment_debug_compiled) {
        (void)base_astronomy;
        set_diag(diagnostics, "");
        return false;
    }
    base_astronomy_ = base_astronomy;
    bool loaded_any = false;

    if (const char* v = std::getenv("VICE_DEBUG_TIME_UTC"); v != nullptr && *v != '\0') {
        if (const auto parsed = parse_iso8601_utc(v)) {
            (void)set_unix_seconds(*parsed);
            loaded_any = true;
        } else if (const auto tod = parse_time_of_day_seconds(v)) {
            (void)set_time_of_day_hours(*tod / 3600.0);
            loaded_any = true;
        } else {
            set_diag(diagnostics, "Invalid VICE_DEBUG_TIME_UTC value.");
            return false;
        }
    }
    if (const char* v = std::getenv("VICE_DEBUG_TIME_SCALE"); v != nullptr && *v != '\0') {
        const auto scale = parse_double_sv(v);
        if (!scale || !set_time_scale(*scale)) {
            set_diag(diagnostics, "Invalid VICE_DEBUG_TIME_SCALE value.");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_TIME_PAUSED"); v != nullptr && *v != '\0') {
        const std::string_view sv{v};
        if (sv == "1" || sv == "true") {
            set_paused(true);
            loaded_any = true;
        } else if (sv == "0" || sv == "false") {
            set_paused(false);
            loaded_any = true;
        } else {
            set_diag(diagnostics, "Invalid VICE_DEBUG_TIME_PAUSED value (expected 0/1).");
            return false;
        }
    }
    if (const char* v = std::getenv("VICE_DEBUG_CYCLE_24H_SECONDS"); v != nullptr && *v != '\0') {
        const auto period = parse_double_sv(v);
        if (!period || !set_cycle_24h_period_seconds(*period)) {
            set_diag(diagnostics, "Invalid VICE_DEBUG_CYCLE_24H_SECONDS value.");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_SUN_ELEV_AZIM"); v != nullptr && *v != '\0') {
        std::istringstream iss{v};
        float elev = 0.0F;
        float azim = 0.0F;
        if (!(iss >> elev >> azim) || !set_sun_override(elev, azim)) {
            set_diag(diagnostics, "VICE_DEBUG_SUN_ELEV_AZIM requires '<elevation_deg> <azimuth_deg>'.");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_MOON_PHASE"); v != nullptr && *v != '\0') {
        const auto phase = parse_double_sv(v);
        if (!phase || !set_moon_phase_override(static_cast<float>(*phase))) {
            set_diag(diagnostics, "Invalid VICE_DEBUG_MOON_PHASE value.");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_MOON_ELEV_AZIM"); v != nullptr && *v != '\0') {
        std::istringstream iss{v};
        float elev = 0.0F;
        float azim = 0.0F;
        if (!(iss >> elev >> azim) || !set_moon_direction_override(elev, azim)) {
            set_diag(diagnostics, "VICE_DEBUG_MOON_ELEV_AZIM requires '<elevation_deg> <azimuth_deg>'.");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_CAMERA_YAW_PITCH_DEG"); v != nullptr && *v != '\0') {
        std::istringstream iss{v};
        float yaw = 0.0F;
        float pitch = 0.0F;
        if (!(iss >> yaw >> pitch) || !set_camera_override(yaw, pitch)) {
            set_diag(diagnostics, "VICE_DEBUG_CAMERA_YAW_PITCH_DEG requires '<yaw_deg> <pitch_deg>' with pitch in [-90, 90].");
            return false;
        }
        // Deliberately does not call activate_from_base(): the camera override
        // must not switch the debug clock on.
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_BLOOM"); v != nullptr && *v != '\0') {
        const std::string_view sv{v};
        if (sv == "1" || sv == "true" || sv == "on") {
            set_bloom_enabled(true);
        } else if (sv == "0" || sv == "false" || sv == "off") {
            set_bloom_enabled(false);
        } else {
            set_diag(diagnostics, "Invalid VICE_DEBUG_BLOOM value (expected 0/1 or off/on).");
            return false;
        }
        // Like the camera override, this does not switch the debug clock on.
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_IBL_SCALE"); v != nullptr && *v != '\0') {
        const auto scale = parse_double_sv(v);
        if (!scale || !set_ibl_scale(static_cast<float>(*scale))) {
            set_diag(diagnostics, "Invalid VICE_DEBUG_IBL_SCALE value (expected 0..16).");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_WEATHER"); v != nullptr && *v != '\0') {
        const auto preset = parse_weather_preset_name(v);
        if (!preset || !set_weather_preset(*preset, 0.0)) {
            set_diag(diagnostics, "Invalid VICE_DEBUG_WEATHER preset (clear|partly_cloudy|overcast|storm|doomsday).");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_WEATHER_PARAMS"); v != nullptr && *v != '\0') {
        RuntimeWeatherParameterPatch patch{};
        std::istringstream iss{v};
        std::string token;
        while (iss >> token) {
            const std::size_t eq = token.find('=');
            if (eq == std::string::npos) {
                set_diag(diagnostics, "VICE_DEBUG_WEATHER_PARAMS entries must be key=value.");
                return false;
            }
            const std::string_view key = std::string_view{token}.substr(0U, eq);
            const auto val = parse_double_sv(std::string_view{token}.substr(eq + 1U));
            if (!val) {
                set_diag(diagnostics, "Invalid numeric value in VICE_DEBUG_WEATHER_PARAMS.");
                return false;
            }
            if (key == "coverage") patch.coverage = static_cast<float>(*val);
            else if (key == "density") patch.density = static_cast<float>(*val);
            else if (key == "precip" || key == "precipitation") patch.precipitation_mm_h = static_cast<float>(*val);
            else if (key == "turbidity") patch.turbidity = static_cast<float>(*val);
            else if (key == "wind_x") patch.wind_x_m_s = static_cast<float>(*val);
            else if (key == "wind_z") patch.wind_z_m_s = static_cast<float>(*val);
            else {
                set_diag(diagnostics, "Unknown key in VICE_DEBUG_WEATHER_PARAMS.");
                return false;
            }
        }
        if (!apply_weather_parameters(patch)) {
            set_diag(diagnostics, "VICE_DEBUG_WEATHER_PARAMS failed validation.");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_WEATHER_CYCLE_SECONDS"); v != nullptr && *v != '\0') {
        const auto period = parse_double_sv(v);
        if (!period || !set_weather_cycle(*period > 0.0, *period)) {
            set_diag(diagnostics, "Invalid VICE_DEBUG_WEATHER_CYCLE_SECONDS value.");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_WEATHER_SEED"); v != nullptr && *v != '\0') {
        const auto seed = parse_u64_sv(v);
        if (!seed || !set_weather_sim_seed(*seed)) {
            set_diag(diagnostics, "Invalid VICE_DEBUG_WEATHER_SEED value (expected unsigned integer).");
            return false;
        }
        loaded_any = true;
    }
    if (const char* v = std::getenv("VICE_DEBUG_WEATHER_COASTAL"); v != nullptr && *v != '\0') {
        const std::string_view sv{v};
        if (sv == "auto") {
            (void)set_weather_sim_coastal_factor(-1.0F);
        } else {
            const auto coastal = parse_double_sv(sv);
            if (!coastal || !set_weather_sim_coastal_factor(static_cast<float>(*coastal))) {
                set_diag(diagnostics, "Invalid VICE_DEBUG_WEATHER_COASTAL value (expected 0..1 or auto).");
                return false;
            }
        }
        loaded_any = true;
    }

    set_diag(diagnostics, "");
    return loaded_any;
}

bool RuntimeEnvironmentDebugController::apply_command_json(
    const std::string_view command_json,
    const RuntimeAstronomySettings& base_astronomy,
    std::string* const diagnostics
) {
    if constexpr (!runtime_environment_debug_compiled) {
        (void)command_json;
        (void)base_astronomy;
        set_diag(diagnostics, "Environment debug controls are disabled in shipping builds.");
        return false;
    }
    base_astronomy_ = base_astronomy;
    const auto action = json_string_field(command_json, "action");
    if (!action) {
        set_diag(diagnostics, "Environment debug command requires an action field.");
        return false;
    }

    if (*action == "status") {
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "reset") {
        reset(base_astronomy);
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "pause") {
        set_paused(true);
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "resume") {
        set_paused(false);
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "scale") {
        const auto val = json_number_field(command_json, "value");
        if (!val || !set_time_scale(*val)) {
            set_diag(diagnostics, "Invalid scale value (expected finite multiplier in [0, 86400]).");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "cycle_24h") {
        const auto seconds = json_number_field(command_json, "seconds");
        if (!seconds || !set_cycle_24h_period_seconds(*seconds)) {
            set_diag(diagnostics, "Invalid cycle_24h period seconds.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "step") {
        const auto seconds = json_number_field(command_json, "seconds");
        if (!seconds || !step_seconds(*seconds)) {
            set_diag(diagnostics, "Invalid step seconds.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "set_time") {
        if (const auto utc = json_string_field(command_json, "utc")) {
            if (const auto parsed = parse_iso8601_utc(*utc)) {
                if (!set_unix_seconds(*parsed)) {
                    set_diag(diagnostics, "UTC timestamp out of supported range.");
                    return false;
                }
                set_diag(diagnostics, "");
                return true;
            }
            if (const auto tod = parse_time_of_day_seconds(*utc)) {
                if (!set_time_of_day_hours(*tod / 3600.0)) {
                    set_diag(diagnostics, "Time of day out of range.");
                    return false;
                }
                set_diag(diagnostics, "");
                return true;
            }
            set_diag(diagnostics, "Could not parse utc time value.");
            return false;
        }
        if (const auto unix_s = json_number_field(command_json, "unix")) {
            if (!set_unix_seconds(*unix_s)) {
                set_diag(diagnostics, "Invalid unix timestamp.");
                return false;
            }
            set_diag(diagnostics, "");
            return true;
        }
        if (const auto hours = json_number_field(command_json, "hours")) {
            if (!set_time_of_day_hours(*hours)) {
                set_diag(diagnostics, "Invalid hours value (expected 0..24).");
                return false;
            }
            set_diag(diagnostics, "");
            return true;
        }
        set_diag(diagnostics, "set_time requires utc, unix, or hours.");
        return false;
    }
    if (*action == "sun") {
        if (json_bool_field(command_json, "auto").value_or(false)) {
            clear_sun_override();
            set_diag(diagnostics, "");
            return true;
        }
        const auto elev = json_number_field(command_json, "elevation");
        const auto azim = json_number_field(command_json, "azimuth");
        if (!elev || !azim || !set_sun_override(static_cast<float>(*elev), static_cast<float>(*azim))) {
            set_diag(diagnostics, "sun requires elevation and azimuth degrees, or auto: true.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "moon") {
        if (json_bool_field(command_json, "auto").value_or(false)) {
            clear_moon_overrides();
            set_diag(diagnostics, "");
            return true;
        }
        bool applied = false;
        if (const auto phase = json_number_field(command_json, "phase")) {
            if (!set_moon_phase_override(static_cast<float>(*phase))) {
                set_diag(diagnostics, "Invalid moon phase.");
                return false;
            }
            applied = true;
        }
        const auto elev = json_number_field(command_json, "elevation");
        const auto azim = json_number_field(command_json, "azimuth");
        if (elev || azim) {
            if (!elev || !azim || !set_moon_direction_override(static_cast<float>(*elev), static_cast<float>(*azim))) {
                set_diag(diagnostics, "Moon direction override requires both elevation and azimuth.");
                return false;
            }
            applied = true;
        }
        if (!applied) {
            set_diag(diagnostics, "moon requires phase, elevation+azimuth, or auto: true.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "weather") {
        if (json_bool_field(command_json, "auto").value_or(false)) {
            clear_weather_override();
            set_diag(diagnostics, "");
            return true;
        }
        const auto preset_name = json_string_field(command_json, "preset");
        if (!preset_name) {
            set_diag(diagnostics, "weather requires preset or auto: true.");
            return false;
        }
        const auto preset = parse_weather_preset_name(*preset_name);
        if (!preset) {
            set_diag(diagnostics, "Unknown weather preset (expected clear|partly_cloudy|overcast|storm|doomsday).");
            return false;
        }
        const double blend = json_number_field(command_json, "blend").value_or(0.0);
        if (!set_weather_preset(*preset, blend)) {
            set_diag(diagnostics, "Invalid weather blend duration.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "weather_params") {
        RuntimeWeatherParameterPatch patch{};
        if (const auto v = json_number_field(command_json, "coverage")) patch.coverage = static_cast<float>(*v);
        if (const auto v = json_number_field(command_json, "density")) patch.density = static_cast<float>(*v);
        if (const auto v = json_number_field(command_json, "precip")) patch.precipitation_mm_h = static_cast<float>(*v);
        if (const auto v = json_number_field(command_json, "turbidity")) patch.turbidity = static_cast<float>(*v);
        if (const auto v = json_number_field(command_json, "wind_x")) patch.wind_x_m_s = static_cast<float>(*v);
        if (const auto v = json_number_field(command_json, "wind_z")) patch.wind_z_m_s = static_cast<float>(*v);
        if (!apply_weather_parameters(patch)) {
            set_diag(diagnostics, "Invalid weather parameter values.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "weather_cycle") {
        const auto period = json_number_field(command_json, "period");
        if (!period || !set_weather_cycle(*period > 0.0, *period)) {
            set_diag(diagnostics, "Invalid weather_cycle period.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }
    if (*action == "weather_sim") {
        if (json_bool_field(command_json, "auto").value_or(false)) {
            clear_weather_sim_overrides();
            set_diag(diagnostics, "");
            return true;
        }
        bool applied = false;
        if (const auto seed_str = json_string_field(command_json, "seed")) {
            const auto seed = parse_u64_sv(*seed_str);
            if (!seed || !set_weather_sim_seed(*seed)) {
                set_diag(diagnostics, "Invalid weather_sim seed.");
                return false;
            }
            applied = true;
        } else if (const auto seed_num = json_number_field(command_json, "seed")) {
            if (!std::isfinite(*seed_num) || *seed_num < 0.0) {
                set_diag(diagnostics, "Invalid weather_sim seed.");
                return false;
            }
            (void)set_weather_sim_seed(static_cast<std::uint64_t>(*seed_num));
            applied = true;
        }
        if (const auto coastal = json_number_field(command_json, "coastal")) {
            if (!set_weather_sim_coastal_factor(static_cast<float>(*coastal))) {
                set_diag(diagnostics, "Invalid weather_sim coastal factor (expected [0, 1] or < 0 for auto).");
                return false;
            }
            applied = true;
        }
        if (!applied) {
            set_diag(diagnostics, "weather_sim requires seed, coastal, or auto: true.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }

    if (*action == "camera") {
        if (json_bool_field(command_json, "auto").value_or(false)) {
            clear_camera_override();
            set_diag(diagnostics, "");
            return true;
        }
        const auto yaw = json_number_field(command_json, "yaw");
        const auto pitch = json_number_field(command_json, "pitch");
        if (!yaw || !pitch || !set_camera_override(static_cast<float>(*yaw), static_cast<float>(*pitch))) {
            set_diag(diagnostics, "camera requires yaw and pitch (pitch in [-90, 90]), or auto.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }

    if (*action == "bloom") {
        const auto enabled = json_bool_field(command_json, "enabled");
        if (!enabled) {
            set_diag(diagnostics, "bloom requires enabled true or false.");
            return false;
        }
        set_bloom_enabled(*enabled);
        set_diag(diagnostics, "");
        return true;
    }

    if (*action == "ibl_scale") {
        if (json_bool_field(command_json, "auto").value_or(false)) {
            clear_ibl_scale();
            set_diag(diagnostics, "");
            return true;
        }
        const auto scale = json_number_field(command_json, "scale");
        if (!scale || !set_ibl_scale(static_cast<float>(*scale))) {
            set_diag(diagnostics, "ibl_scale requires scale in [0, 16], or auto.");
            return false;
        }
        set_diag(diagnostics, "");
        return true;
    }

    set_diag(diagnostics, "Unknown environment debug action.");
    return false;
}

std::string serialize_environment_debug_snapshot_json(
    const RuntimeEnvironmentDebugSnapshot& s
) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(4);
    out << "{\"active\":" << (s.active ? "true" : "false")
        << ",\"paused\":" << (s.paused ? "true" : "false")
        << ",\"utc\":\"" << s.utc_iso8601 << "\""
        << ",\"unix_s\":" << std::setprecision(2) << s.unix_seconds
        << ",\"tod_h\":" << std::setprecision(4) << s.time_of_day_hours
        << ",\"scale\":" << std::setprecision(2) << s.time_scale
        << ",\"cycle_24h_s\":" << s.cycle_24h_period_seconds
        << ",\"sun\":{\"override\":" << (s.sun_override ? "true" : "false")
        << ",\"elev_deg\":" << std::setprecision(2) << s.sun_elevation_degrees
        << ",\"azim_deg\":" << s.sun_azimuth_degrees
        << ",\"dir\":[" << std::setprecision(4) << s.sun_direction.x << "," << s.sun_direction.y << "," << s.sun_direction.z << "]}"
        << ",\"moon\":{\"phase_override\":" << (s.moon_phase_override ? "true" : "false")
        << ",\"dir_override\":" << (s.moon_direction_override ? "true" : "false")
        << ",\"phase\":" << s.moon_phase
        << ",\"illum\":" << s.moon_illumination
        << ",\"elev_deg\":" << std::setprecision(2) << s.moon_elevation_degrees
        << ",\"azim_deg\":" << s.moon_azimuth_degrees
        << ",\"direct\":" << std::setprecision(5) << s.moon_direct_intensity
        << ",\"ambient\":" << s.moon_ambient_intensity
        << ",\"dir\":[" << std::setprecision(4) << s.moon_direction.x << "," << s.moon_direction.y << "," << s.moon_direction.z << "]}"
        << ",\"weather\":{\"override\":" << (s.weather_override ? "true" : "false")
        << ",\"cycle\":" << (s.weather_cycle ? "true" : "false")
        << ",\"cycle_s\":" << std::setprecision(2) << s.weather_cycle_period_seconds
        << ",\"preset\":\"" << weather_preset_name(s.weather_preset) << "\""
        << ",\"coverage\":" << std::setprecision(3) << s.cloud_coverage
        << ",\"precip_mm_h\":" << std::setprecision(2) << s.precipitation_mm_h
        << ",\"turbidity\":" << s.turbidity
        << ",\"source\":\"" << weather_source_name(s.weather_source) << "\""
        << ",\"sim\":{\"seed\":\"" << s.weather_sim_seed << "\""
        << ",\"coastal\":" << std::setprecision(3) << s.weather_sim_coastal_factor
        << ",\"regime\":\"" << weather_regime_name(s.weather_regime) << "\""
        << ",\"temp_c\":" << std::setprecision(2) << s.temperature_c
        << ",\"rh\":" << std::setprecision(3) << s.relative_humidity
        << ",\"pressure_hpa\":" << std::setprecision(2) << s.pressure_hpa
        << ",\"wind_m_s\":" << std::setprecision(2) << s.wind_speed_m_s
        << ",\"wind_deg\":" << std::setprecision(1) << s.wind_direction_deg
        << ",\"vis_m\":" << std::setprecision(0) << s.visibility_m
        << ",\"fog\":" << std::setprecision(3) << s.fog_density
        << ",\"wetness\":" << std::setprecision(3) << s.surface_wetness << "}}";
    out << ",\"planets\":[";
    {
        static constexpr std::array<std::string_view, solar_system_planet_count> names{
            "mercury", "venus", "mars", "jupiter", "saturn"};
        for (std::size_t k = 0; k < solar_system_planet_count; ++k) {
            const RuntimeEnvironmentDebugPlanet& planet = s.planets[k];
            out << (k == 0U ? "" : ",") << "{\"name\":\"" << names[k] << "\""
                << ",\"alt_deg\":" << std::setprecision(2) << planet.altitude_degrees
                << ",\"az_deg\":" << planet.azimuth_degrees
                << ",\"mag\":" << planet.apparent_magnitude
                << ",\"ra_deg\":" << planet.ra_degrees
                << ",\"dec_deg\":" << planet.dec_degrees << "}";
        }
    }
    out << "]";
    out << ",\"milky_way\":{\"galactic_center_alt_deg\":" << std::setprecision(2) << s.galactic_center_altitude_degrees
        << ",\"galactic_center_az_deg\":" << s.galactic_center_azimuth_degrees
        << ",\"core_surface_brightness_mag_arcsec2\":" << std::setprecision(2) << milky_way_core_surface_brightness
        << ",\"visibility\":" << std::setprecision(4) << s.milky_way_factor
        << ",\"core_radiance\":" << std::setprecision(8) << s.milky_way_core_radiance << "}";
    out << ",\"airglow\":{\"zenith_mag_arcsec2\":" << std::setprecision(3) << s.airglow_zenith_mag
        << ",\"zenith_radiance\":" << std::setprecision(8) << s.airglow_zenith_radiance
        << ",\"zenith_sky_brightness_mag_arcsec2\":" << std::setprecision(3) << s.zenith_sky_mag << "}";
    out << "}";
    return out.str();
}

} // namespace vice::runtime
