#include <vice/rigid_body/planetary_terrain_physics.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <utility>

int main() {
    using namespace vice;

    world::PlanetaryBodyDesc body;
    world::PersistentId::Bytes body_bytes{};
    body_bytes[15] = 7U;
    body.id = world::PersistentId{body_bytes};
    body.center = {1.0e9, 2.0e6, -2.0e9};
    body.equatorial_radius_m = 100.0;
    body.polar_radius_m = 98.0;
    body.rotation_period_seconds = 100.0;
    body.gravitational_parameter_m3_s2 = 1.0e6;
    const auto initial_pose = world::evaluate_planetary_body_pose(
        body, body.rotation_epoch_unix_seconds
    );
    assert(initial_pose.has_value());

    const world::PlanetaryTerrainTileId tile{
        .body = body.id,
        .face = world::PlanetaryCubeFace::positive_x,
        .level = 0U,
        .x = 0U,
        .y = 0U,
    };
    world::PlanetaryTerrainBuildSettings build_settings;
    build_settings.resolution = 9U;
    build_settings.skirt_depth_m = 2.0;
    build_settings.elevation_m = [](double, double) { return 0.0; };
    auto build = world::build_planetary_terrain_tile(body, tile, build_settings);
    assert(build);
    assert(build.mesh.surface_vertex_count == 81U);
    assert(build.mesh.surface_index_count == 384U);
    assert(build.mesh.vertices.size() > build.mesh.surface_vertex_count);
    assert(build.mesh.indices.size() > build.mesh.surface_index_count);
    auto mesh = std::make_shared<world::PlanetaryTerrainMesh>(std::move(build.mesh));
    const std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>, 1U> selected{mesh};

    const auto region_origin = world::GlobalPosition{
        body.center.x + body.equatorial_radius_m,
        body.center.y,
        body.center.z,
    };
    world::RegionDesc region{
        .id = world::RegionId{31U},
        .simulation_island = world::SimulationIslandId{31U},
        .origin = region_origin,
        .streaming_cell = {},
        .fidelity = world::RegionFidelity::full,
        .bounds = world::RegionBounds{
            .min = {-200.0F, -200.0F, -200.0F},
            .max = {200.0F, 200.0F, 200.0F},
        },
    };

    auto domain = rigid_body::Domain::create(simulation::DomainId{31U}, "planetary terrain");
    assert(domain != nullptr);

    // Occupy the first generated IDs to prove that the adapter checks the
    // actual Domain namespaces instead of assuming the high range is unused.
    const auto occupied_participant = simulation::ParticipantId{
        std::numeric_limits<std::uint64_t>::max()
    };
    rigid_body::BoxBodyDesc occupied_body;
    occupied_body.participant = occupied_participant;
    occupied_body.motion = rigid_body::MotionType::static_body;
    occupied_body.position = {0.0F, 0.0F, 0.0F};
    assert(domain->create_box(occupied_body));

    const rigid_body::ShapeId occupied_shape{
        std::numeric_limits<std::uint64_t>::max() - 1U
    };
    assert(domain->register_shape(
        occupied_shape, rigid_body::ShapeDesc{rigid_body::SphereShapeDesc{1.0F}}
    ));

    rigid_body::PlanetaryTerrainPhysics physics;
    assert(physics.valid());
    const auto admitted = physics.sync(region, *domain, body, *initial_pose, selected);
    assert(admitted);
    assert(admitted.created_patches == 1U);
    assert(admitted.active_patches == 1U);
    assert(admitted.active_triangles == 128U);
    assert(domain->body_count() == 2U);
    assert(domain->shape_count() == 2U);

    const std::uint64_t expected_collision_bytes =
        static_cast<std::uint64_t>(mesh->surface_vertex_count) * sizeof(math::Vec3) +
        static_cast<std::uint64_t>(mesh->surface_index_count) * sizeof(std::uint32_t);
    assert(physics.resident_bytes() == expected_collision_bytes);
    assert(admitted.active_bytes == expected_collision_bytes);

    // Invalid surface indices are rejected before mutating the live patch.
    auto corrupt_mesh = std::make_shared<world::PlanetaryTerrainMesh>(*mesh);
    corrupt_mesh->indices[0] = corrupt_mesh->surface_vertex_count;
    const std::array<std::shared_ptr<const world::PlanetaryTerrainMesh>, 1U> corrupt_selection{
        corrupt_mesh
    };
    const auto rejected = physics.sync(region, *domain, body, *initial_pose, corrupt_selection);
    assert(!rejected);
    assert(physics.patch_count() == 1U);
    assert(domain->body_count() == 2U);

    // A tile must fit the assigned region: no accidental global-to-float cast
    // may silently put millions of metres into a region-local Jolt frame.
    auto narrow_region = region;
    narrow_region.bounds = world::RegionBounds{
        .min = {-1.0F, -1.0F, -1.0F},
        .max = {1.0F, 1.0F, 1.0F},
    };
    rigid_body::PlanetaryTerrainPhysics bounds_guard;
    const auto out_of_bounds = bounds_guard.sync(
        narrow_region, *domain, body, *initial_pose, selected
    );
    assert(!out_of_bounds);
    assert(bounds_guard.patch_count() == 0U);
    assert(domain->body_count() == 2U);

    const auto quarter_pose = world::evaluate_planetary_body_pose(
        body, body.rotation_epoch_unix_seconds + body.rotation_period_seconds * 0.25
    );
    assert(quarter_pose.has_value());
    const auto moved = physics.sync(region, *domain, body, *quarter_pose, selected);
    assert(moved);
    assert(moved.updated_patches == 1U);
    assert(moved.active_patches == 1U);
    const auto state = domain->body_state(
        simulation::ParticipantId{std::numeric_limits<std::uint64_t>::max() - 1U}
    );
    assert(state.has_value());
    assert(std::abs(state->orientation.y) > 0.6F);
    assert(std::abs(state->orientation.w) > 0.6F);

    const auto cleared = physics.clear(*domain);
    assert(cleared);
    assert(cleared.removed_patches == 1U);
    assert(cleared.active_patches == 0U);
    assert(physics.patch_count() == 0U);
    assert(domain->body_count() == 1U);
    assert(domain->shape_count() == 1U);

    // Teardown also releases the adapter-owned Jolt shape if external region
    // shutdown has already removed its native body.
    const auto re_admitted = physics.sync(region, *domain, body, *initial_pose, selected);
    assert(re_admitted);
    assert(re_admitted.created_patches == 1U);
    const simulation::ParticipantId externally_removed{
        std::numeric_limits<std::uint64_t>::max() - 2U
    };
    assert(domain->body_state(externally_removed).has_value());
    assert(domain->destroy_body(externally_removed));
    const auto recovered_clear = physics.clear(*domain);
    assert(recovered_clear);
    assert(recovered_clear.removed_patches == 1U);
    assert(domain->body_count() == 1U);
    assert(domain->shape_count() == 1U);

    assert(domain->destroy_body(occupied_participant));
    assert(domain->unregister_shape(occupied_shape));
    assert(domain->body_count() == 0U);
    assert(domain->shape_count() == 0U);

    std::cout << "planetary terrain Jolt admission, local frames, spin updates and teardown passed\n";
    return 0;
}
