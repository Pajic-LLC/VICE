#include <vice/runtime/directional_shadow.hpp>
#include <vice/runtime/render_streaming.hpp>
#include <vice/runtime/scene.hpp>
#include <vice/world/world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <optional>

namespace {

vice::world::PersistentId id(const std::size_t index) {
    static constexpr std::array<const char*, 10> ids{
        "61000000-0000-4000-8000-000000000001",
        "61000000-0000-4000-8000-000000000002",
        "61000000-0000-4000-8000-000000000003",
        "61000000-0000-4000-8000-000000000004",
        "61000000-0000-4000-8000-000000000005",
        "61000000-0000-4000-8000-000000000006",
        "61000000-0000-4000-8000-000000000007",
        "61000000-0000-4000-8000-000000000008",
        "61000000-0000-4000-8000-000000000009",
        "61000000-0000-4000-8000-000000000010",
    };
    const auto parsed = vice::world::PersistentId::parse(ids.at(index));
    assert(parsed.has_value());
    return *parsed;
}

static_assert(
    vice::runtime::resolve_runtime_directional_shadow_path(
        vice::runtime::RuntimeDirectionalShadowMode::automatic,
        false
    ) == vice::runtime::RuntimeDirectionalShadowPath::cascaded
);
static_assert(
    vice::runtime::resolve_runtime_directional_shadow_path(
        vice::runtime::RuntimeDirectionalShadowMode::automatic,
        true
    ) == vice::runtime::RuntimeDirectionalShadowPath::ray_traced
);
static_assert(
    vice::runtime::resolve_runtime_directional_shadow_path(
        vice::runtime::RuntimeDirectionalShadowMode::cascaded,
        true
    ) == vice::runtime::RuntimeDirectionalShadowPath::cascaded
);
static_assert(
    vice::runtime::resolve_runtime_directional_shadow_path(
        vice::runtime::RuntimeDirectionalShadowMode::ray_traced,
        false
    ) == vice::runtime::RuntimeDirectionalShadowPath::cascaded
);
static_assert(
    vice::runtime::resolve_runtime_directional_shadow_path(
        vice::runtime::RuntimeDirectionalShadowMode::ray_traced,
        true
    ) == vice::runtime::RuntimeDirectionalShadowPath::ray_traced
);

static_assert(
    vice::runtime::runtime_directional_shadow_active_path(
        vice::runtime::RuntimeDirectionalShadowMode::automatic,
        true,
        false
    ) == vice::runtime::RuntimeDirectionalShadowPath::cascaded
);
static_assert(
    vice::runtime::runtime_directional_shadow_active_path(
        vice::runtime::RuntimeDirectionalShadowMode::automatic,
        true,
        true
    ) == vice::runtime::RuntimeDirectionalShadowPath::ray_traced
);
static_assert(
    vice::runtime::runtime_directional_shadow_active_path(
        vice::runtime::RuntimeDirectionalShadowMode::cascaded,
        true,
        true
    ) == vice::runtime::RuntimeDirectionalShadowPath::cascaded
);
static_assert(
    vice::runtime::make_runtime_directional_shadow_telemetry(
        vice::runtime::RuntimeDirectionalShadowMode::ray_traced,
        false,
        false
    ).active_path == vice::runtime::RuntimeDirectionalShadowPath::cascaded
);
static_assert(
    vice::runtime::make_runtime_directional_shadow_telemetry(
        vice::runtime::RuntimeDirectionalShadowMode::ray_traced,
        true,
        true
    ).active_path == vice::runtime::RuntimeDirectionalShadowPath::ray_traced
);

static_assert(!vice::runtime::runtime_directional_shadow_requires_depth_prepass(
    vice::runtime::RuntimeDirectionalShadowPath::cascaded
));
static_assert(vice::runtime::runtime_directional_shadow_requires_depth_prepass(
    vice::runtime::RuntimeDirectionalShadowPath::ray_traced
));

} // namespace

int main() {
    using namespace vice;

    runtime::RuntimeSceneRenderer renderer;
    assert(renderer.directional_shadow_mode() == runtime::RuntimeDirectionalShadowMode::automatic);
    auto shadow_telemetry = renderer.directional_shadow_telemetry();
    assert(shadow_telemetry.requested_mode == runtime::RuntimeDirectionalShadowMode::automatic);
    assert(shadow_telemetry.active_path == runtime::RuntimeDirectionalShadowPath::cascaded);
    assert(!shadow_telemetry.ray_tracing_supported);
    assert(!shadow_telemetry.ray_query_visibility_available);

    renderer.set_directional_shadow_mode(runtime::RuntimeDirectionalShadowMode::cascaded);
    assert(renderer.directional_shadow_mode() == runtime::RuntimeDirectionalShadowMode::cascaded);
    assert(renderer.directional_shadow_telemetry().requested_mode ==
        runtime::RuntimeDirectionalShadowMode::cascaded);
    renderer.set_directional_shadow_mode(runtime::RuntimeDirectionalShadowMode::ray_traced);
    assert(renderer.directional_shadow_mode() == runtime::RuntimeDirectionalShadowMode::ray_traced);
    assert(renderer.directional_shadow_telemetry().requested_mode ==
        runtime::RuntimeDirectionalShadowMode::ray_traced);

    const auto supported_without_visibility = runtime::make_runtime_directional_shadow_telemetry(
        runtime::RuntimeDirectionalShadowMode::automatic,
        true,
        false
    );
    assert(supported_without_visibility.active_path == runtime::RuntimeDirectionalShadowPath::cascaded);
    assert(supported_without_visibility.ray_tracing_supported);
    assert(!supported_without_visibility.ray_query_visibility_available);

    const auto active_ray_query = runtime::make_runtime_directional_shadow_telemetry(
        runtime::RuntimeDirectionalShadowMode::automatic,
        true,
        true
    );
    assert(active_ray_query.active_path == runtime::RuntimeDirectionalShadowPath::ray_traced);
    assert(active_ray_query.ray_query_visibility_available);

    world::World scene;
    assert(scene.register_region(world::RegionDesc{
        .id = world::RegionId{1U},
        .simulation_island = world::SimulationIslandId{1U},
        .bounds = world::RegionBounds{
            .min = {-50.0F, -50.0F, -50.0F},
            .max = {50.0F, 50.0F, 50.0F},
        },
    }));

    for (std::size_t index = 0; index < 10U; ++index) {
        const auto entity = scene.create_entity(id(index));
        assert(entity.has_value());
        assert(scene.set_spatial_state(*entity, world::SpatialState{
            .global_position = {static_cast<double>(index + 1U), 2.0, 3.0},
            .region = world::RegionId{1U},
        }));
        world::Light light;
        light.type = index == 0U ? world::LightType::directional : world::LightType::point;
        light.range = light.type == world::LightType::point ? 20.0F : 0.0F;
        light.intensity = static_cast<float>(index + 1U);
        assert(scene.set_light(*entity, light));
    }

    auto lights = runtime::collect_runtime_lights(scene);
    assert(lights.size() == runtime::max_runtime_lights);
    assert(lights.front().entity == id(0));
    assert(lights.back().entity == id(7));
    assert(lights.front().light.type == world::LightType::directional);
    assert(runtime::select_runtime_shadow_light(lights) == std::optional<std::size_t>{0U});
    assert(std::abs(lights.front().direction.x) < 0.0001F);
    assert(std::abs(lights.front().direction.y) < 0.0001F);
    assert(std::abs(lights.front().direction.z + 1.0F) < 0.0001F);

    const auto first = scene.find(id(0));
    assert(first.has_value());
    assert(scene.set_authored_transform(*first, world::AuthoredTransform{
        .rotation = {0.0F, 1.0F, 0.0F, 0.0F},
    }));
    lights = runtime::collect_runtime_lights(scene);
    assert(std::abs(lights.front().direction.z - 1.0F) < 0.0001F);

    const auto second = scene.find(id(1));
    assert(second.has_value());
    assert(scene.set_spatial_state(*second, world::SpatialState{
        .global_position = {17.0, 4.0, -2.0},
        .region = world::RegionId{1U},
    }));
    lights = runtime::collect_runtime_lights(scene);
    assert(lights[1].position.x == 17.0F);
    assert(lights[1].position.y == 4.0F);
    assert(lights[1].position.z == -2.0F);

    auto disabled = scene.light(*first);
    assert(disabled.has_value());
    disabled->enabled = false;
    assert(scene.set_light(*first, *disabled));
    lights = runtime::collect_runtime_lights(scene);
    assert(lights.front().entity == id(1));
    assert(lights.back().entity == id(8));
    assert(!runtime::select_runtime_shadow_light(lights).has_value());

    const auto late_sun_id = world::PersistentId::parse("61000000-0000-4000-8000-000000000020").value();
    const auto camera_id = world::PersistentId::parse("61000000-0000-4000-8000-000000000021").value();
    const auto late_sun = scene.create_entity(late_sun_id);
    const auto camera = scene.create_entity(camera_id);
    assert(late_sun && camera);
    const auto place = [&](world::EntityId entity, world::GlobalPosition position) {
        assert(scene.set_spatial_state(entity, {position, world::RegionId{1U}}));
    };
    place(*late_sun, {});
    place(*camera, {10.0, 2.0, 3.0});
    assert(scene.set_light(*late_sun, world::Light{.type = world::LightType::directional}));
    assert(scene.set_camera(*camera, world::Camera{.primary = true}));
    const auto near_end = runtime::build_runtime_render_resident_scene(scene);
    assert(near_end && near_end.scene.lights.size() == runtime::max_runtime_lights);
    assert(near_end.scene.lights[0].entity == late_sun_id);
    assert(near_end.scene.lights[1].entity == id(9));

    place(*camera, {17.0, 4.0, -2.0});
    const auto near_moved_light = runtime::build_runtime_render_resident_scene(scene);
    assert(near_moved_light && near_moved_light.scene.lights.size() == runtime::max_runtime_lights);
    assert(near_moved_light.scene.lights[0].entity == late_sun_id);
    assert(near_moved_light.scene.lights[1].entity == id(1));

    place(*camera, {});
    for (std::size_t index = 1; index <= 6; ++index) {
        const auto fixture = scene.find(id(index)).value();
        place(fixture, {0.0, 0.0, 0.36 + 0.01 * static_cast<double>(index)});
        assert(scene.set_light(fixture, {.type = world::LightType::point, .range = 0.30F}));
    }
    const auto backward = scene.find(id(7)).value();
    place(backward, {0.0, 0.0, 0.3});
    assert(scene.set_light(backward, {.type = world::LightType::spot, .range = 18.0F, .spot_axis_z = 1.0F}));
    const auto crossing = scene.find(id(8)).value();
    place(crossing, {5.0, 0.0, -3.0});
    assert(scene.set_light(crossing, {.type = world::LightType::spot, .range = 3.0F,
        .spot_half_angle_degrees = 12.0F, .spot_axis_x = -1.0F, .spot_axis_z = 0.0F}));
    const auto ahead = scene.find(id(9)).value();
    place(ahead, {0.0, 0.0, -4.0});
    assert(scene.set_light(ahead, {.type = world::LightType::point, .range = 1.0F}));

    const auto contains = [](const auto& result, const world::PersistentId entity) {
        return std::any_of(result.scene.lights.begin(), result.scene.lights.end(),
            [entity](const auto& light) { return light.entity == entity; });
    };
    const auto distance_only = runtime::build_runtime_render_resident_scene(scene);
    assert(contains(distance_only, id(7)) && !contains(distance_only, id(8)) && !contains(distance_only, id(9)));
    const auto toward_fixtures = runtime::build_runtime_render_resident_scene(scene, 16.0F / 9.0F);
    assert(toward_fixtures && toward_fixtures.scene.lights.front().entity == late_sun_id);
    assert(toward_fixtures.scene.lights.size() == runtime::max_runtime_lights);
    assert(toward_fixtures.scene.lights[1].entity == id(8));
    assert(toward_fixtures.scene.lights[2].entity == id(9));
    assert(toward_fixtures.scene.lights[3].entity == id(7));

    assert(scene.set_authored_transform(*camera, {.rotation = {0.0F, 1.0F, 0.0F, 0.0F}}));
    const auto turned_away = runtime::build_runtime_render_resident_scene(scene, 16.0F / 9.0F);
    assert(turned_away && contains(turned_away, id(7)) && !contains(turned_away, id(8)));
    return 0;
}
