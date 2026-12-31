#include <vice/runtime/module_api.hpp>

#include <algorithm>
#include <cmath>

namespace {

using namespace vice::runtime::module;

constexpr double polar_radius_m = 6'356'752.314245;
constexpr EntityId benchmark_camera() {
    EntityId id{};
    id.bytes[0] = 0x61;
    id.bytes[1] = 0x62;
    id.bytes[6] = 0x40;
    id.bytes[8] = 0x80;
    id.bytes[15] = 0x01;
    return id;
}
constexpr EntityId benchmark_vehicle() {
    EntityId id{};
    id.bytes[0] = 0x61;
    id.bytes[1] = 0x62;
    id.bytes[6] = 0x40;
    id.bytes[8] = 0x80;
    id.bytes[15] = 0x04;
    return id;
}

class PlanetaryTerrainBenchmarkGame final : public Game {
public:
    bool on_start(Context& context) override {
        if (context.configure_world_clock(false, 1000U, true) != Result::success)
            return false;
        WorldClockSnapshot clock{};
        if (context.read_world_clock(clock) != Result::success) return false;
        set_camera(context, 0.0);
        return true;
    }

    void on_update(Context& context, double) override {
        WorldClockSnapshot clock{};
        if (context.read_world_clock(clock) != Result::success ||
            clock.ticks_per_second == 0U) return;
        const double seconds = static_cast<double>(clock.ticks) /
            static_cast<double>(clock.ticks_per_second);
        set_camera(context, seconds);

        const float throttle = seconds < 1.0 ? 0.0F : (seconds > 18.0 ? 0.0F : 0.22F);
        const float steering = seconds > 3.5
            ? static_cast<float>(0.025 * std::sin((seconds - 3.5) * 0.42))
            : 0.0F;
        (void)context.control_vehicle(benchmark_vehicle(), throttle, steering,
                                      seconds > 18.0 ? 1.0F : 0.0F);
    }

    void on_frame(Context&, Frame& frame) override {
        frame.clear_color = {0.025F, 0.035F, 0.05F, 1.0F};
    }

private:
    static void set_camera(Context& context, double seconds) {
        constexpr double flyover_seconds = 3.5;
        double altitude = 320.0;
        double z = 300.0;
        if (seconds <= flyover_seconds) {
            const double blend = std::clamp(seconds / flyover_seconds, 0.0, 1.0);
            altitude = 2'400.0 + (320.0 - 2'400.0) * blend;
            z = 5'400.0 + (300.0 - 5'400.0) * blend;
        } else {
            z = 300.0 - 18.0 * (seconds - flyover_seconds);
        }

        CameraPose pose{};
        pose.position[0] = 0.0;
        pose.position[1] = polar_radius_m + altitude;
        pose.position[2] = z;
        // A small downward pitch keeps the fly-over horizon and the lower
        // near-ground receiver field in the same deterministic camera path.
        // Negative X rotation pitches -Z forward downward toward -Y (terrain/props).
        pose.rotation[0] = -0.10452846F;
        pose.rotation[1] = 0.0F;
        pose.rotation[2] = 0.0F;
        pose.rotation[3] = 0.99452190F;
        (void)context.set_camera_pose(benchmark_camera(), pose);
    }
};

} // namespace

VICE_GAME_MODULE(PlanetaryTerrainBenchmarkGame)
