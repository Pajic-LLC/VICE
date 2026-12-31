#include <vice/dev/cli.hpp>
#include <vice/runtime/debug_session.hpp>
#include <vice/runtime/dev_session.hpp>
#include <vice/runtime/environment_debug.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#define CHECK(c) do { if (!(c)) { std::cerr << "Failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice;

    // 1. Offline env-eval CLI test
    {
        const std::vector<std::string_view> args{
            "runtime", "env-eval",
            "--lat", "25.7617", "--lon", "-80.1918",
            "--utc", "2026-06-21T02:00:00Z",
            "--moon-phase", "0.5",
            "--moon", "50", "180",
            "--weather", "overcast",
        };
        const auto result = dev::execute(args);
        CHECK(result.exit_code == dev::exit_success);
        CHECK(result.json.find("\"schema\":\"vice.dev.v1\"") != std::string::npos);
        CHECK(result.json.find("\"command\":\"runtime.env.eval\"") != std::string::npos);
        CHECK(result.json.find("\"ok\":true") != std::string::npos);
        CHECK(result.json.find("\"utc\":\"2026-06-21T02:00:00Z\"") != std::string::npos);
        CHECK(result.json.find("\"preset\":\"overcast\"") != std::string::npos);
    }

    // 2. Live session transport round-trip test for `vice runtime env <session> ...`
    {
        const auto temp_root = std::filesystem::temp_directory_path() / "vice_runtime_env_cli_test";
        std::error_code ec;
        std::filesystem::remove_all(temp_root, ec);
        const runtime::RuntimeDevSession session{
            .id = "env-test-session",
            .root = temp_root,
        };
        std::string diag;
        CHECK(runtime::prepare_runtime_dev_session(session, &diag));
        CHECK(runtime::publish_runtime_dev_snapshot(session, 1U, "{\"ok\":true}\n", &diag));

        std::atomic<bool> stop{false};
        std::thread mock_player([&] {
            runtime::RuntimeAstronomySettings astro{};
            runtime::RuntimeEnvironmentDebugController ctrl{astro};
            while (!stop.load()) {
                const auto req = runtime::read_runtime_debug_request(session);
                if (req && req.kind == runtime::RuntimeDebugRequestKind::environment_debug) {
                    std::string err;
                    const bool ok = ctrl.apply_command_json(req.environment_payload, astro, &err);
                    const auto eval = ctrl.evaluate(
                        astro, 0U, runtime::runtime_weather_preset(runtime::RuntimeWeatherPreset::partly_cloudy)
                    );
                    const auto snap = runtime::serialize_environment_debug_snapshot_json(eval.snapshot);
                    const std::string payload = ok
                        ? ("{\"ok\":true,\"state\":" + snap + "}")
                        : ("{\"ok\":false,\"error\":\"" + err + "\",\"state\":" + snap + "}");
                    (void)runtime::publish_runtime_debug_response(session, req.request_id, payload, nullptr);
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
            }
        });

        const std::string session_path = runtime::runtime_dev_session_path(session).generic_string();
        const std::vector<std::string_view> args{
            "runtime", "env", session_path, "weather", "doomsday", "--blend", "4"
        };
        const auto res = dev::execute(args);
        stop.store(true);
        mock_player.join();

        CHECK(res.exit_code == dev::exit_success);
        CHECK(res.json.find("\"command\":\"runtime.env\"") != std::string::npos);
        CHECK(res.json.find("\"ok\":true") != std::string::npos);
        CHECK(res.json.find("\"preset\":\"doomsday\"") != std::string::npos);
        std::filesystem::remove_all(temp_root, ec);
    }

    // 3. Offline env-eval weather simulation knobs (--seed, --coastal)
    {
        const std::vector<std::string_view> args{
            "runtime", "env-eval",
            "--lat", "25.77", "--lon", "-80.19",
            "--utc", "2025-07-15T20:30:00Z",
            "--seed", "42", "--coastal", "0.85",
        };
        const auto res = dev::execute(args);
        CHECK(res.exit_code == dev::exit_success);
        CHECK(res.json.find("\"source\":\"sim\"") != std::string::npos);
        CHECK(res.json.find("\"seed\":\"42\"") != std::string::npos);
        CHECK(res.json.find("\"pressure_hpa\":") != std::string::npos);
    }

    std::cout << "runtime_env_cli_tests passed\n";
    return 0;
}
