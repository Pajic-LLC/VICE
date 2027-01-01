#include <vice/dev/cli.hpp>

#include <vice/runtime/debug_session.hpp>
#include <vice/runtime/environment_debug.hpp>
#include <vice/world/persistent_id.hpp>

#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace vice::dev {
namespace {

void append_json_string(std::string& output, const std::string_view value) {
    static constexpr char hex[] = "0123456789abcdef";
    output.push_back('"');
    for (const unsigned char character : value) {
        switch (character) {
        case '"': output += "\\\""; break;
        case '\\': output += "\\\\"; break;
        case '\b': output += "\\b"; break;
        case '\f': output += "\\f"; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default:
            if (character < 0x20U) {
                output += "\\u00";
                output.push_back(hex[(character >> 4U) & 0x0fU]);
                output.push_back(hex[character & 0x0fU]);
            } else {
                output.push_back(static_cast<char>(character));
            }
            break;
        }
    }
    output.push_back('"');
}

[[nodiscard]] std::string make_envelope(
    const std::string_view command,
    const bool ok,
    const std::vector<std::string>& diagnostics,
    const std::string_view data_json
) {
    std::string out;
    out.reserve(256U + data_json.size());
    out += "{\"schema\":\"vice.dev.v1\",\"command\":";
    append_json_string(out, command);
    out += ",\"ok\":";
    out += ok ? "true" : "false";
    out += ",\"diagnostics\":[";
    for (std::size_t i = 0U; i < diagnostics.size(); ++i) {
        if (i != 0U) out.push_back(',');
        append_json_string(out, diagnostics[i]);
    }
    out += "],\"data\":";
    out += data_json;
    out += "}\n";
    return out;
}

[[nodiscard]] std::optional<std::uint64_t> parse_u64(const std::string_view sv) noexcept {
    if (sv.empty()) return std::nullopt;
    std::uint64_t val = 0U;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) return std::nullopt;
    return val;
}

[[nodiscard]] std::optional<double> parse_number(const std::string_view s) noexcept {
    if (s.empty()) return std::nullopt;
    std::string copy{s};
    char* end = nullptr;
    const double val = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str() || *end != '\0' || !std::isfinite(val)) return std::nullopt;
    return val;
}

[[nodiscard]] std::optional<std::string> build_env_command_json(
    const std::span<const std::string_view> args,
    std::string& error
) {
    if (args.empty()) {
        error = "Missing environment subcommand (status|pause|resume|reset|scale|cycle-24h|set-time|step|sun|moon|weather|weather-params|weather-cycle|camera|bloom|ibl-scale).";
        return std::nullopt;
    }
    const std::string_view sub = args[0];
    if (sub == "status" || sub == "pause" || sub == "resume" || sub == "reset") {
        if (args.size() != 1U) {
            error = "Subcommand takes no extra arguments.";
            return std::nullopt;
        }
        return "{\"action\":\"" + std::string{sub} + "\"}";
    }
    if (sub == "scale") {
        if (args.size() != 2U || !parse_number(args[1])) {
            error = "Usage: scale <multiplier>";
            return std::nullopt;
        }
        return "{\"action\":\"scale\",\"value\":" + std::string{args[1]} + "}";
    }
    if (sub == "cycle-24h") {
        if (args.size() != 2U || !parse_number(args[1])) {
            error = "Usage: cycle-24h <seconds>";
            return std::nullopt;
        }
        return "{\"action\":\"cycle_24h\",\"seconds\":" + std::string{args[1]} + "}";
    }
    if (sub == "step") {
        if (args.size() != 2U || !parse_number(args[1])) {
            error = "Usage: step <seconds>";
            return std::nullopt;
        }
        return "{\"action\":\"step\",\"seconds\":" + std::string{args[1]} + "}";
    }
    if (sub == "set-time") {
        if (args.size() != 2U) {
            error = "Usage: set-time <ISO-8601-UTC|HH:MM[:SS]|hours>";
            return std::nullopt;
        }
        std::string json = "{\"action\":\"set_time\",\"utc\":";
        append_json_string(json, args[1]);
        json += "}";
        return json;
    }
    if (sub == "sun") {
        if (args.size() == 2U && args[1] == "auto") {
            return "{\"action\":\"sun\",\"auto\":true}";
        }
        if (args.size() == 3U && parse_number(args[1]) && parse_number(args[2])) {
            return "{\"action\":\"sun\",\"elevation\":" + std::string{args[1]} +
                   ",\"azimuth\":" + std::string{args[2]} + "}";
        }
        error = "Usage: sun <elev_deg> <azim_deg> | sun auto";
        return std::nullopt;
    }
    if (sub == "moon") {
        if (args.size() == 2U && args[1] == "auto") {
            return "{\"action\":\"moon\",\"auto\":true}";
        }
        if (args.size() == 2U && parse_number(args[1])) {
            return "{\"action\":\"moon\",\"phase\":" + std::string{args[1]} + "}";
        }
        if (args.size() == 4U && parse_number(args[1]) && parse_number(args[2]) && parse_number(args[3])) {
            return "{\"action\":\"moon\",\"phase\":" + std::string{args[1]} +
                   ",\"elevation\":" + std::string{args[2]} +
                   ",\"azimuth\":" + std::string{args[3]} + "}";
        }
        error = "Usage: moon <phase_0_to_1> [<elev_deg> <azim_deg>] | moon auto";
        return std::nullopt;
    }
    if (sub == "camera") {
        if (args.size() == 2U && args[1] == "auto") {
            return "{\"action\":\"camera\",\"auto\":true}";
        }
        if (args.size() == 3U && parse_number(args[1]) && parse_number(args[2])) {
            return "{\"action\":\"camera\",\"yaw\":" + std::string{args[1]} +
                   ",\"pitch\":" + std::string{args[2]} + "}";
        }
        error = "Usage: camera <yaw_deg> <pitch_deg> | camera auto";
        return std::nullopt;
    }
    if (sub == "bloom") {
        if (args.size() == 2U && (args[1] == "on" || args[1] == "off")) {
            return args[1] == "on" ? std::string{"{\"action\":\"bloom\",\"enabled\":true}"}
                                   : std::string{"{\"action\":\"bloom\",\"enabled\":false}"};
        }
        error = "Usage: bloom on|off";
        return std::nullopt;
    }
    if (sub == "ibl-scale") {
        if (args.size() == 2U && args[1] == "auto") {
            return std::string{"{\"action\":\"ibl_scale\",\"auto\":true}"};
        }
        if (args.size() == 2U) {
            const auto scale = parse_number(args[1]);
            if (scale && *scale >= 0.0 && *scale <= 16.0) {
                std::ostringstream value;
                value.imbue(std::locale::classic());
                value.precision(9);
                value << *scale;
                return "{\"action\":\"ibl_scale\",\"scale\":" + value.str() + "}";
            }
        }
        error = "Usage: ibl-scale <0..16> | ibl-scale auto";
        return std::nullopt;
    }
    if (sub == "weather") {
        if (args.size() == 2U && args[1] == "auto") {
            return "{\"action\":\"weather\",\"auto\":true}";
        }
        if (args.size() == 2U) {
            std::string json = "{\"action\":\"weather\",\"preset\":";
            append_json_string(json, args[1]);
            json += "}";
            return json;
        }
        if (args.size() == 4U && args[2] == "--blend" && parse_number(args[3])) {
            std::string json = "{\"action\":\"weather\",\"preset\":";
            append_json_string(json, args[1]);
            json += ",\"blend\":" + std::string{args[3]} + "}";
            return json;
        }
        error = "Usage: weather <preset> [--blend <seconds>] | weather auto";
        return std::nullopt;
    }
    if (sub == "weather-params") {
        if (args.size() < 3U || (args.size() % 2U) == 0U) {
            error = "Usage: weather-params [--coverage F] [--density F] [--precip F] [--turbidity F] [--wind-x F] [--wind-z F]";
            return std::nullopt;
        }
        std::string json = "{\"action\":\"weather_params\"";
        for (std::size_t i = 1U; i + 1U < args.size(); i += 2U) {
            const std::string_view flag = args[i];
            const std::string_view val = args[i + 1U];
            if (!parse_number(val)) {
                error = "Expected numeric value for " + std::string{flag};
                return std::nullopt;
            }
            if (flag == "--coverage") json += ",\"coverage\":" + std::string{val};
            else if (flag == "--density") json += ",\"density\":" + std::string{val};
            else if (flag == "--precip") json += ",\"precip\":" + std::string{val};
            else if (flag == "--turbidity") json += ",\"turbidity\":" + std::string{val};
            else if (flag == "--wind-x") json += ",\"wind_x\":" + std::string{val};
            else if (flag == "--wind-z") json += ",\"wind_z\":" + std::string{val};
            else {
                error = "Unknown weather-params flag: " + std::string{flag};
                return std::nullopt;
            }
        }
        json += "}";
        return json;
    }
    if (sub == "weather-cycle") {
        if (args.size() != 2U || !parse_number(args[1])) {
            error = "Usage: weather-cycle <period_seconds>";
            return std::nullopt;
        }
        return "{\"action\":\"weather_cycle\",\"period\":" + std::string{args[1]} + "}";
    }
    if (sub == "weather-sim") {
        if (args.size() == 2U && args[1] == "auto") {
            return "{\"action\":\"weather_sim\",\"auto\":true}";
        }
        if (args.size() < 3U || (args.size() % 2U) == 0U) {
            error = "Usage: weather-sim [--seed <u64>] [--coastal <0..1|auto>] | weather-sim auto";
            return std::nullopt;
        }
        std::string json = "{\"action\":\"weather_sim\"";
        for (std::size_t i = 1U; i + 1U < args.size(); i += 2U) {
            const std::string_view flag = args[i];
            const std::string_view val = args[i + 1U];
            if (flag == "--seed") {
                if (!parse_u64(val)) {
                    error = "Expected unsigned integer for --seed";
                    return std::nullopt;
                }
                json += ",\"seed\":\"" + std::string{val} + "\"";
            } else if (flag == "--coastal") {
                if (val == "auto") {
                    json += ",\"coastal\":-1";
                } else {
                    const auto n = parse_number(val);
                    if (!n || *n < 0.0 || *n > 1.0) {
                        error = "Expected 0..1 or auto for --coastal";
                        return std::nullopt;
                    }
                    json += ",\"coastal\":" + std::string{val};
                }
            } else {
                error = "Unknown weather-sim flag: " + std::string{flag};
                return std::nullopt;
            }
        }
        json += "}";
        return json;
    }
    error = "Unknown environment subcommand: " + std::string{sub};
    return std::nullopt;
}

} // namespace

CommandResult execute_runtime_env(
    const std::filesystem::path& runtime_session_path,
    const std::span<const std::string_view> subargs
) {
    std::string build_error;
    const auto payload = build_env_command_json(subargs, build_error);
    if (!payload) {
        return CommandResult{
            .exit_code = exit_usage,
            .json = make_envelope("runtime.env", false, {build_error}, "null"),
        };
    }

    const auto session = runtime::RuntimeDevSession{
        .id = runtime_session_path.filename().string(),
        .root = runtime_session_path.parent_path(),
    };
    const auto request_id = world::PersistentId::random().to_string();
    std::string diagnostics;
    if (!runtime::publish_runtime_environment_debug_request(session, request_id, *payload, &diagnostics)) {
        return CommandResult{
            .exit_code = exit_unavailable,
            .json = make_envelope("runtime.env", false, {diagnostics}, "null"),
        };
    }

    const auto response = runtime::wait_for_runtime_debug_response(
        session, request_id, std::chrono::milliseconds{3000}
    );
    if (!response) {
        return CommandResult{
            .exit_code = exit_unavailable,
            .json = make_envelope("runtime.env", false,
                {response.diagnostics.empty() ? "Runtime did not answer environment debug request." : response.diagnostics},
                "null"),
        };
    }

    const bool applied_ok = response.payload.find("\"ok\":true") != std::string::npos;
    return CommandResult{
        .exit_code = applied_ok ? exit_success : exit_validation,
        .json = make_envelope("runtime.env", applied_ok, {}, response.payload),
    };
}

CommandResult execute_runtime_env_eval(
    const std::span<const std::string_view> flags
) {
    runtime::RuntimeAstronomySettings astro{};
    runtime::RuntimeEnvironmentDebugController controller{astro};
    runtime::RuntimeWeatherParameterPatch weather_patch{};
    bool has_weather_patch = false;

    for (std::size_t i = 0U; i < flags.size(); ++i) {
        const std::string_view flag = flags[i];
        const auto require_val = [&](std::string_view name) -> std::optional<std::string_view> {
            if (i + 1U >= flags.size()) return std::nullopt;
            (void)name;
            return flags[++i];
        };
        if (flag == "--lat") {
            const auto v = require_val(flag);
            const auto n = v ? parse_number(*v) : std::nullopt;
            if (!n) return {.exit_code = exit_usage, .json = make_envelope("runtime.env.eval", false, {"Invalid --lat"}, "null")};
            astro.observer_latitude_degrees = *n;
        } else if (flag == "--lon") {
            const auto v = require_val(flag);
            const auto n = v ? parse_number(*v) : std::nullopt;
            if (!n) return {.exit_code = exit_usage, .json = make_envelope("runtime.env.eval", false, {"Invalid --lon"}, "null")};
            astro.observer_longitude_degrees = *n;
        } else if (flag == "--utc") {
            const auto v = require_val(flag);
            if (!v) return {.exit_code = exit_usage, .json = make_envelope("runtime.env.eval", false, {"Missing --utc"}, "null")};
            if (const auto parsed = runtime::parse_iso8601_utc(*v)) {
                (void)controller.set_unix_seconds(*parsed);
            } else if (const auto tod = runtime::parse_time_of_day_seconds(*v)) {
                (void)controller.set_time_of_day_hours(*tod / 3600.0);
            } else {
                return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --utc"}, "null")};
            }
        } else if (flag == "--step") {
            const auto v = require_val(flag);
            const auto n = v ? parse_number(*v) : std::nullopt;
            if (!n || !controller.step_seconds(*n)) return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --step"}, "null")};
        } else if (flag == "--sun") {
            if (i + 2U >= flags.size()) return {.exit_code = exit_usage, .json = make_envelope("runtime.env.eval", false, {"--sun requires <elev> <azim>"}, "null")};
            const auto e = parse_number(flags[++i]);
            const auto a = parse_number(flags[++i]);
            if (!e || !a || !controller.set_sun_override(static_cast<float>(*e), static_cast<float>(*a))) {
                return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --sun values"}, "null")};
            }
        } else if (flag == "--moon-phase") {
            const auto v = require_val(flag);
            const auto n = v ? parse_number(*v) : std::nullopt;
            if (!n || !controller.set_moon_phase_override(static_cast<float>(*n))) {
                return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --moon-phase"}, "null")};
            }
        } else if (flag == "--moon") {
            if (i + 2U >= flags.size()) return {.exit_code = exit_usage, .json = make_envelope("runtime.env.eval", false, {"--moon requires <elev> <azim>"}, "null")};
            const auto e = parse_number(flags[++i]);
            const auto a = parse_number(flags[++i]);
            if (!e || !a || !controller.set_moon_direction_override(static_cast<float>(*e), static_cast<float>(*a))) {
                return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --moon values"}, "null")};
            }
        } else if (flag == "--weather") {
            const auto v = require_val(flag);
            const auto preset = v ? runtime::parse_weather_preset_name(*v) : std::nullopt;
            if (!preset || !controller.set_weather_preset(*preset, 0.0)) {
                return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --weather preset"}, "null")};
            }
        } else if (flag == "--coverage") {
            const auto v = require_val(flag);
            const auto n = v ? parse_number(*v) : std::nullopt;
            if (!n) return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --coverage"}, "null")};
            weather_patch.coverage = static_cast<float>(*n);
            has_weather_patch = true;
        } else if (flag == "--turbidity") {
            const auto v = require_val(flag);
            const auto n = v ? parse_number(*v) : std::nullopt;
            if (!n) return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --turbidity"}, "null")};
            weather_patch.turbidity = static_cast<float>(*n);
            has_weather_patch = true;
        } else if (flag == "--seed") {
            const auto v = require_val(flag);
            const auto n = v ? parse_u64(*v) : std::nullopt;
            if (!n || !controller.set_weather_sim_seed(*n)) {
                return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --seed"}, "null")};
            }
        } else if (flag == "--coastal") {
            const auto v = require_val(flag);
            if (!v) return {.exit_code = exit_usage, .json = make_envelope("runtime.env.eval", false, {"Missing --coastal"}, "null")};
            if (*v == "auto") {
                (void)controller.set_weather_sim_coastal_factor(-1.0F);
            } else {
                const auto n = parse_number(*v);
                if (!n || !controller.set_weather_sim_coastal_factor(static_cast<float>(*n))) {
                    return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid --coastal"}, "null")};
                }
            }
        } else {
            return {.exit_code = exit_usage, .json = make_envelope("runtime.env.eval", false, {"Unknown flag: " + std::string{flag}}, "null")};
        }
    }

    if (!runtime::runtime_astronomy_settings_valid(astro)) {
        return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid astronomy coordinates."}, "null")};
    }
    if (has_weather_patch && !controller.apply_weather_parameters(weather_patch)) {
        return {.exit_code = exit_validation, .json = make_envelope("runtime.env.eval", false, {"Invalid weather parameter patch."}, "null")};
    }

    const auto eval = controller.evaluate(
        astro,
        0U,
        runtime::runtime_weather_preset(runtime::RuntimeWeatherPreset::partly_cloudy),
        0.0F,
        runtime::RuntimeWeatherSimSettings{},
        runtime::RuntimeWeatherSource::simulation,
        true
    );
    return CommandResult{
        .exit_code = exit_success,
        .json = make_envelope("runtime.env.eval", true, {},
            runtime::serialize_environment_debug_snapshot_json(eval.snapshot)),
    };
}

} // namespace vice::dev
