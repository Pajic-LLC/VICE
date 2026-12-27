#include <vice/jobs/jobs.hpp>
#include <vice/runtime/module_loader.hpp>
#include <vice/runtime/module_api.hpp>
#include <vice/platform/dynamic_library.hpp>
#include <vice/rigid_body/authored_simulation.hpp>
#include <vice/tools/world_cooker.hpp>
#include <vice/world/snapshot_file.hpp>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "Gameplay integration: " << message << '\n'; std::exit(1); }
}
vice::world::PersistentId id(const char* text) { return *vice::world::PersistentId::parse(text); }
}
int main() {
    using namespace vice;
    const auto parsed = tools::world_cooker::parse_source_manifest(
        "vice-world-source 1\nresource 93000000-0000-4000-8000-000000000008\n"
        "region 1 10 1000000000000 0 0 0 0 0 full none\nregion 2 20 1000000000000 0 0 0 0 0 inactive none\n"
        "entity 93000000-0000-4000-8000-000000000001 spatial 1000000000000 -0.5 0 1 rigid_box static 100 0.5 100 0 0 0 0 0 0 0.5 0 discrete solid\n"
        "entity 93000000-0000-4000-8000-000000000002 spatial 1000000000000.25 5 0 1 rigid_box dynamic 0.5 0.5 0.5 0 0 0 0 0 0 0.5 0 discrete solid\n"
        "entity 93000000-0000-4000-8000-000000000003 spatial 1000000000020 3 0 1 rigid_box kinematic 0.5 0.5 0.5 0 0 0 0 0 0 0.5 0 discrete solid\n"
        "entity 93000000-0000-4000-8000-000000000004 spatial 1000000000000 3 0 2 rigid_box dynamic 0.5 0.5 0.5 0 0 0 0 0 0 0.5 0 discrete solid\n"
        "entity 93000000-0000-4000-8000-000000000006 spatial 1000000000000 0 0 1 camera perspective 60 .1 200 primary\n"
        "entity 93000000-0000-4000-8000-000000000007 spatial 1000000000000 0 0 1 resource render_mesh 93000000-0000-4000-8000-000000000008\n"
        "entity 93000000-0000-4000-8000-000000000005 none\n");
    require(parsed.snapshot.has_value(), "parse arbitrary authored project");
    world::World world;
    require(world.restore(*parsed.snapshot), "restore project");
    jobs::Scheduler jobs{jobs::SchedulerConfig{.worker_count = 1}};
    rigid_body::AuthoredSimulation physics;
    require(physics.reset(world, jobs), "initialize shared simulation");
    const auto actor_id = id("93000000-0000-4000-8000-000000000002");
    const auto actor = *world.find(actor_id);
    auto loaded = runtime::load_game_module(VICE_RUNTIME_GAMEPLAY_MODULE);
    require(static_cast<bool>(loaded), "load actual compiled gameplay module");
    project::Manifest manifest;
    runtime::GameContext context{manifest, world, &physics};
    runtime::GameModuleLifecycle lifecycle{*loaded.module, context};
    require(lifecycle.start(), "module queries, controls and rejection contracts");
    require(world.rigid_box(actor)->linear_velocity.y == 4 && physics.body(actor_id)->linear_velocity.y == 4,
        "start control immediately publishes actual solver velocity to World");
    std::string diagnostics;
    auto library = platform::DynamicLibrary::load(VICE_RUNTIME_GAMEPLAY_MODULE, &diagnostics);
    require(static_cast<bool>(library), "open exported retained-context probe");
    using Probe = std::uint32_t (*)() noexcept;
    const auto probe = reinterpret_cast<Probe>(library->symbol("vice_gameplay_probe", &diagnostics));
    require(probe && probe() == static_cast<std::uint32_t>(runtime::module::Result::wrong_phase), "retained context rejected outside callback");
    platform::Event key{platform::KeyEvent{.pressed = true}};
    lifecycle.event(key);
    require(world.rigid_box(actor)->linear_velocity.x == 5 && world.rigid_box(actor)->linear_velocity.y == 8,
        "input callback controls arbitrary authored dynamic body");
    lifecycle.update(1.0 / 120.0);
    require(physics.step(&diagnostics), "controlled bodies step without reset or stale-state failure");
    require(world.spatial_state(actor)->global_position.x > 1000000000000.25 && world.spatial_state(actor)->global_position.y > 5,
        "input changes actual simulation at large-world coordinates");
    render::Color color;
    lifecycle.frame(color);
    require(color.red == 0.75F, "render callback can read state but cannot mutate physics");
    const auto eye = *world.find(id("93000000-0000-4000-8000-000000000006"));
    const auto trim = *world.find(id("93000000-0000-4000-8000-000000000007"));
    for (int i = 0; i < 3; ++i) {
        if (i == 2) require(physics.step(&diagnostics), "step after late visual writes");
        lifecycle.frame(color);
        const auto solved = world.spatial_state(actor)->global_position;
        const auto camera = world.spatial_state(eye)->global_position;
        const auto panel = world.spatial_state(trim)->global_position;
        require(color.red == 0.75F && camera.x == solved.x && panel.x == solved.x &&
                camera.y == solved.y + 1 && panel.y == solved.y, "poses match the latest solved body even on repeated frames");
    }
    world::World resumed;
    const auto encoded = world::encode_world_snapshot(world.snapshot());
    const auto decoded = world::decode_world_snapshot(encoded.bytes);
    require(decoded.snapshot && resumed.restore(*decoded.snapshot), "persist controlled World state");
    rigid_body::AuthoredSimulation restored;
    require(restored.reset(resumed, jobs) && restored.step(), "resume controlled motion");
    require(resumed.spatial_state(*resumed.find(actor_id))->global_position.x > world.spatial_state(actor)->global_position.x,
        "resume retains module-controlled horizontal velocity");
    // A held local HUD must slow authored physics itself, not only a HUD clock.
    // Compare identical initial dynamic boxes in the actual Jolt solver. When
    // released, the next wall tick must be a single step, never catch-up.
    const auto after_ticks = [&](runtime::SessionAuthority mode, bool held,
                                 unsigned wall_ticks, bool then_release) {
        world::World fixture;
        require(fixture.restore(*parsed.snapshot), "restore clock fixture");
        rigid_body::AuthoredSimulation solver;
        require(solver.reset(fixture, jobs), "initialize clock fixture");
        runtime::OfflineFocus focus{mode};
        focus.request(held, 3.25F);
        for (unsigned i = 0; i < wall_ticks; ++i) {
            if (focus.consume_fixed_wall_tick()) require(solver.step(), "clocked solver step");
        }
        if (then_release) {
            focus.request(false, 0);
            require(focus.consume_fixed_wall_tick() && solver.step(), "release resumes instantly");
        }
        return fixture.spatial_state(*fixture.find(actor_id))->global_position.y;
    };
    using Mode = runtime::SessionAuthority;
    const auto offline_y = after_ticks(Mode::offline_local, true, 120, false);
    const auto full_y = after_ticks(Mode::offline_local, false, 120, false);
    require(std::abs(offline_y - after_ticks(Mode::offline_local, false, 30, false)) < 1.e-6 &&
        offline_y > full_y + 1., "local focus is exactly 30 unmodified physical steps per 120 wall ticks");
    require(std::abs(after_ticks(Mode::networked, true, 120, false) - full_y) < 1.e-6 &&
        std::abs(after_ticks(Mode::unknown, true, 120, false) - full_y) < 1.e-6,
        "online and unknown hosts run full speed under the same request");
    require(std::abs(after_ticks(Mode::offline_local, true, 120, true) -
        after_ticks(Mode::offline_local, false, 31, false)) < 1.e-6, "no release catch-up in solver");
    auto externally_edited = *world.rigid_box(actor);
    externally_edited.friction = 0.75F;
    require(world.set_rigid_box(actor, externally_edited), "external edit fixture");
    const auto before = physics.body(actor_id)->linear_velocity.x;
    require(physics.set_body_velocity(actor_id, {99, 0, 0}, {}) == rigid_body::BodyControlResult::reset_required &&
        physics.body(actor_id)->linear_velocity.x == before, "controls do not conceal stale external body edits");
    lifecycle.stop();
    require(probe() == static_cast<std::uint32_t>(runtime::module::Result::wrong_phase), "retained API rejected after stop");
    return 0;
}
