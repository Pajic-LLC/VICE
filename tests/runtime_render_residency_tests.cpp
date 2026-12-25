#include <vice/runtime/render_streaming.hpp>
#include <vice/world/world.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>
#include <iostream>
#include <optional>
#include <string_view>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "runtime render residency test failed: " << message << '\n';
    std::exit(1);
}

[[nodiscard]] vice::world::PersistentId required_id(const char* const text) {
    const auto parsed = vice::world::PersistentId::parse(text);
    require(parsed.has_value(), "fixed UUID parses");
    return *parsed;
}

[[nodiscard]] const vice::runtime::RenderMeshInstance* find_mesh(
    const vice::runtime::RuntimeRenderResidentScene& scene,
    const vice::world::PersistentId entity
) {
    for (const auto& mesh : scene.meshes) {
        if (mesh.entity == entity) return &mesh;
    }
    return nullptr;
}

} // namespace

int main() {
    using namespace vice;

    world::World world_state;
    const world::RegionDesc full_region{
        .id = world::RegionId{10U},
        .simulation_island = world::SimulationIslandId{10U},
        .origin = {1'000'000'000.0, 0.0, 0.0},
        .streaming_cell = {10, 0, 0},
        .fidelity = world::RegionFidelity::full,
    };
    const world::RegionDesc reduced_region{
        .id = world::RegionId{20U},
        .simulation_island = world::SimulationIslandId{20U},
        .origin = {1'000'001'000.0, 0.0, 0.0},
        .streaming_cell = {20, 0, 0},
        .fidelity = world::RegionFidelity::reduced,
    };
    const world::RegionDesc inactive_region{
        .id = world::RegionId{30U},
        .simulation_island = world::SimulationIslandId{30U},
        .origin = {1'000'002'000.0, 0.0, 0.0},
        .streaming_cell = {30, 0, 0},
        .fidelity = world::RegionFidelity::inactive,
    };
    require(world_state.register_region(inactive_region), "inactive region registers");
    require(world_state.register_region(full_region), "full region registers");
    require(world_state.register_region(reduced_region), "reduced region registers");

    const world::ResourceId mesh_resource{required_id("81000000-0000-4000-8000-000000000001")};
    const world::ResourceId environment_resource{required_id("81000000-0000-4000-8000-000000000002")};
    const world::ResourceId sky_resource{required_id("81000000-0000-4000-8000-000000000003")};
    require(world_state.create_resource(sky_resource).has_value(), "sky resource registers");
    require(world_state.create_resource(mesh_resource).has_value(), "mesh resource registers");
    require(world_state.create_resource(environment_resource).has_value(), "environment resource registers");

    const auto full_mesh_id = required_id("81000000-0000-4000-8000-000000000010");
    const auto reduced_mesh_id = required_id("81000000-0000-4000-8000-000000000020");
    const auto inactive_mesh_id = required_id("81000000-0000-4000-8000-000000000030");
    const auto full_light_id = required_id("81000000-0000-4000-8000-000000000040");
    const auto inactive_light_id = required_id("81000000-0000-4000-8000-000000000050");
    const auto reduced_probe_id = required_id("81000000-0000-4000-8000-000000000060");
    const auto inactive_probe_id = required_id("81000000-0000-4000-8000-000000000070");
    const auto camera_id = required_id("81000000-0000-4000-8000-000000000080");

    const auto add_mesh = [&](const world::PersistentId id, const world::RegionDesc& region, const double x) {
        const auto entity = world_state.create_entity(id);
        require(entity.has_value(), "mesh entity creates");
        require(world_state.set_spatial_state(*entity, world::SpatialState{
            .global_position = {x, 0.0, 0.0},
            .region = region.id,
        }), "mesh spatial state");
        require(world_state.set_resource_reference(*entity, world::ResourceReference{
            .role = world::ResourceRole::render_mesh,
            .resource = mesh_resource,
        }), "mesh reference");
        return *entity;
    };

    const auto full_mesh = add_mesh(full_mesh_id, full_region, full_region.origin.x + 5.0);
    const auto reduced_mesh = add_mesh(reduced_mesh_id, reduced_region, reduced_region.origin.x + 7.0);
    add_mesh(inactive_mesh_id, inactive_region, inactive_region.origin.x + 9.0);

    const auto add_light = [&](const world::PersistentId id, const world::RegionDesc& region) {
        const auto entity = world_state.create_entity(id);
        require(entity.has_value(), "light entity creates");
        require(world_state.set_spatial_state(*entity, world::SpatialState{
            .global_position = region.origin,
            .region = region.id,
        }), "light spatial state");
        require(world_state.set_light(*entity, world::Light{
            .type = world::LightType::point,
            .color = {1.0F, 1.0F, 1.0F},
            .intensity = 2.0F,
            .range = 20.0F,
            .enabled = true,
        }), "light state");
    };
    add_light(full_light_id, full_region);
    add_light(inactive_light_id, inactive_region);

    const auto add_probe = [&](const world::PersistentId id, const world::RegionDesc& region) {
        const auto entity = world_state.create_entity(id);
        require(entity.has_value(), "probe entity creates");
        require(world_state.set_spatial_state(*entity, world::SpatialState{
            .global_position = region.origin,
            .region = region.id,
        }), "probe spatial state");
        require(world_state.set_reflection_probe(*entity, world::ReflectionProbe{
            .half_extents = {10.0F, 10.0F, 10.0F},
            .blend_distance = 1.0F,
            .priority = 0,
            .enabled = true,
        }), "probe state");
        require(world_state.set_resource_reference(*entity, world::ResourceReference{
            .role = world::ResourceRole::reflection_environment,
            .resource = environment_resource,
        }), "probe environment reference");
        require(world_state.set_resource_reference(*entity, world::ResourceReference{
            .role = world::ResourceRole::sky_environment,
            .resource = sky_resource,
        }), "probe sky profile reference");
    };
    add_probe(reduced_probe_id, reduced_region);
    add_probe(inactive_probe_id, inactive_region);

    const auto camera = world_state.create_entity(camera_id);
    require(camera.has_value(), "camera entity creates");
    require(world_state.set_spatial_state(*camera, world::SpatialState{
        .global_position = inactive_region.origin,
        .region = inactive_region.id,
    }), "camera spatial state");
    require(world_state.set_camera(*camera, world::Camera{
        .projection = world::CameraProjection::perspective,
        .vertical_fov_radians = 1.0F,
        .near_plane = 0.1F,
        .far_plane = 1000.0F,
        .primary = true,
    }), "primary camera state");

    auto build = runtime::build_runtime_render_resident_scene(world_state);
    require(static_cast<bool>(build), "initial resident scene builds");
    require(build.scene.interactive_camera_position == inactive_region.origin, "actual local camera ranks interactive geometry");
    require(build.scene.residency.regions.size() == 2U, "full and reduced regions are resident");
    require(build.scene.residency.regions[0].region == full_region.id, "resident regions sort by RegionId");
    require(build.scene.residency.regions[0].cell == full_region.streaming_cell, "full region keeps cell identity");
    require(build.scene.residency.regions[1].region == reduced_region.id, "reduced region stays resident");
    require(build.scene.residency.regions[1].cell == reduced_region.streaming_cell, "reduced region keeps cell identity");
    require(!build.scene.residency.resident(inactive_region.id), "inactive region is not resident");
    require(build.scene.meshes.size() == 2U, "inactive mesh is filtered");
    require(find_mesh(build.scene, full_mesh_id) != nullptr, "full mesh is resident");
    require(find_mesh(build.scene, reduced_mesh_id) != nullptr, "reduced mesh is resident");
    require(find_mesh(build.scene, inactive_mesh_id) == nullptr, "inactive mesh is absent");
    require(build.scene.lights.size() == 1U && build.scene.lights[0].entity == full_light_id,
        "inactive authored light is filtered");
    require(build.scene.reflection_probes.size() == 1U &&
        build.scene.reflection_probes[0].entity == reduced_probe_id,
        "inactive local reflection probe is filtered");
    require(build.scene.reflection_probes[0].sky_environment == sky_resource,
        "resident probes retain their sky profile independently of the local radiance");
    require(runtime::primary_camera_view(world_state, 16.0F / 9.0F).has_value(),
        "primary camera remains authoritative in an inactive region");

    require(world_state.set_region_fidelity(full_region.id, world::RegionFidelity::inactive),
        "full region can become inactive");
    require(world_state.set_region_fidelity(inactive_region.id, world::RegionFidelity::full),
        "inactive region can become full");
    build = runtime::build_runtime_render_resident_scene(world_state);
    require(static_cast<bool>(build), "fidelity-transition scene builds");
    require(find_mesh(build.scene, full_mesh_id) == nullptr, "newly inactive mesh leaves resident scene");
    require(find_mesh(build.scene, inactive_mesh_id) != nullptr, "newly full mesh enters resident scene");
    require(build.scene.lights.size() == 1U && build.scene.lights[0].entity == inactive_light_id,
        "light residency follows fidelity transition");
    require(build.scene.reflection_probes.size() == 2U,
        "probe residency follows fidelity transition while reduced remains resident");

    const auto identity_before = world_state.persistent_id(reduced_mesh);
    const auto position_before = world_state.spatial_state(reduced_mesh)->global_position;
    require(world_state.handoff_spatial(reduced_mesh, inactive_region.id), "mesh hands off across cells");
    build = runtime::build_runtime_render_resident_scene(world_state);
    require(static_cast<bool>(build), "handoff scene builds");
    const auto* handed_off = find_mesh(build.scene, reduced_mesh_id);
    require(handed_off != nullptr, "handed-off mesh remains resident in target full region");
    require(handed_off->spatial.region == inactive_region.id, "handoff updates render region identity");
    require(build.scene.residency.cell(handed_off->spatial.region) ==
        std::optional{inactive_region.streaming_cell}, "handoff resolves target streaming cell");
    require(world_state.persistent_id(reduced_mesh) == identity_before, "handoff preserves persistent identity");
    require(world_state.spatial_state(reduced_mesh)->global_position == position_before,
        "handoff preserves authoritative global position");

    world::World small_world;
    const world::RegionDesc small_region{
        .id = world::RegionId{1U},
        .simulation_island = world::SimulationIslandId{1U},
        .streaming_cell = {},
        .fidelity = world::RegionFidelity::full,
    };
    require(small_world.register_region(small_region), "small-world region registers");
    require(small_world.create_resource(mesh_resource).has_value(), "small-world mesh resource registers");
    const auto small_entity = small_world.create_entity(required_id("81000000-0000-4000-8000-000000000090"));
    require(small_entity.has_value(), "small-world entity creates");
    require(small_world.set_spatial_state(*small_entity, world::SpatialState{
        .global_position = {2.0, 3.0, 4.0},
        .region = small_region.id,
    }), "small-world spatial state");
    require(small_world.set_resource_reference(*small_entity, world::ResourceReference{
        .role = world::ResourceRole::render_mesh,
        .resource = mesh_resource,
    }), "small-world mesh reference");
    const auto small_build = runtime::build_runtime_render_resident_scene(small_world);
    require(static_cast<bool>(small_build) && small_build.scene.meshes.size() == 1U,
        "single full region keeps existing small-world behavior");

    // Generated neutral vehicles: the canonical upstream importer schema,
    // not a model name, game relation or arbitrary linked city prop, classifies
    // independently authored render parts for the shared resource planner.
    using K = world::ComponentValueKind;
    const auto kind = required_id("4a422162-09ab-48e9-a7bd-400100000001");
    const world::ComponentTypeDesc part{{required_id("4a422162-09ab-48e9-a7bd-400100000002")},
        "Vehicle render part",1,{{1,K::real,"pivot_x"},{2,K::real,"pivot_y"},{3,K::real,"pivot_z"},
        {4,K::integer,"wheel_slot"},{5,K::real,"rest_suspension"},{6,K::boolean,"roll"}}};
    const world::ComponentTypeDesc steering{{required_id("4a422162-09ab-48e9-a7bd-400100000003")},
        "Steering column",1,{{1,K::real,"pivot_x"},{2,K::real,"pivot_y"},{3,K::real,"pivot_z"},
        {4,K::real,"axis_x"},{5,K::real,"axis_y"},{6,K::real,"axis_z"},{7,K::real,"ratio"},{8,K::real,"lock"}}};
    const world::ComponentPayload wheel_component{part.id,1,{{1,0.0},{2,0.0},{3,0.0},{4,std::int64_t{0}},{5,0.0},{6,true}}};
    const world::ComponentPayload steering_component{steering.id,1,{{1,0.0},{2,0.0},{3,0.0},{4,0.0},
        {5,0.0},{6,1.0},{7,1.0},{8,0.5}}};
    require(world_state.register_component_type(part) && world_state.register_component_type(steering), "canonical vehicle schemas register");
    auto car_id=required_id("82000000-0000-4000-8000-000000000001");
    auto other_car_id=required_id("82000000-0000-4000-8000-000000000002");
    const auto add_car=[&](world::PersistentId id) {
        auto car=add_mesh(id,inactive_region,inactive_region.origin.x+5.0);
        world::RigidBox box; box.half_extents={0.85F,0.25F,1.8F};
        require(world_state.set_rigid_box(car,box) && world_state.set_vehicle(car,{}), "dynamic vehicle root");
    };
    add_car(car_id); add_car(other_car_id);
    const auto wheel_id=required_id("82000000-0000-4000-8000-000000000003");
    const auto steering_id=required_id("82000000-0000-4000-8000-000000000004");
    const auto bare_id=required_id("82000000-0000-4000-8000-000000000005");
    const auto wrong_parent_id=required_id("82000000-0000-4000-8000-000000000006");
    const auto off_id=required_id("82000000-0000-4000-8000-000000000007");
    const auto duplicate_id=required_id("82000000-0000-4000-8000-000000000008");
    const auto physical_id=required_id("82000000-0000-4000-8000-000000000009");
    const auto ambiguous_id=required_id("82000000-0000-4000-8000-00000000000a");
    for (auto id : {wheel_id,steering_id,bare_id,wrong_parent_id,duplicate_id,physical_id,ambiguous_id}) {
        const auto entity=add_mesh(id,inactive_region,inactive_region.origin.x+8.0);
        if (id==physical_id) require(world_state.set_rigid_box(entity,{}), "physical linked part");
    }
    add_mesh(off_id,full_region,full_region.origin.x+8.0);
    const auto link=[&](world::PersistentId owner, world::PersistentId child,
                        const std::optional<world::ComponentPayload>& payload) {
        const world::RelationKey key{owner,kind,child};
        require(world_state.add_relation(key), "authored vehicle edge");
        if (payload) require(world_state.set_relation_component(key,*payload), "typed vehicle edge");
        return key;
    };
    link(car_id,wheel_id,wheel_component);
    link(car_id,steering_id,steering_component);
    link(car_id,bare_id,std::nullopt);
    link(reduced_mesh_id,wrong_parent_id,wheel_component);
    link(car_id,off_id,wheel_component);
    link(car_id,duplicate_id,wheel_component);
    link(other_car_id,duplicate_id,wheel_component);
    link(car_id,physical_id,wheel_component);
    auto ambiguous=link(car_id,ambiguous_id,wheel_component);
    require(world_state.set_relation_component(ambiguous,steering_component), "ambiguous role fixture");
    const auto vehicle_build=runtime::build_runtime_render_resident_scene(world_state);
    require(static_cast<bool>(vehicle_build), "typed interactive scene builds");
    require(vehicle_build.scene.additional_interactive_entities == std::vector{wheel_id,steering_id},
        "only unique resident, typed render-only vehicle children get interactive nomination");
    require(find_mesh(vehicle_build.scene,bare_id) && find_mesh(vehicle_build.scene,physical_id),
        "unprioritized ordinary render meshes still render");

    (void)full_mesh;
    return 0;
}
