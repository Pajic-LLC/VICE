#include <vice/world/planetary_collision.hpp>

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <numbers>
#include <vector>

namespace {

vice::world::PlanetaryBodyDesc make_body() {
    using namespace vice::world;
    PlanetaryBodyDesc body;
    PersistentId::Bytes bytes{};
    bytes[15] = 17U;
    body.id = PersistentId{bytes};
    body.center = {1.0e8, 2.0e6, -1.0e8};
    return body;
}

vice::world::PlanetaryCollisionPatchCandidate candidate(
    const vice::world::PersistentId body,
    const vice::world::PlanetaryCubeFace face,
    const double x,
    const double radius,
    const std::uint64_t triangles,
    const std::uint64_t bytes
) {
    return {
        .tile = {.body=body,.face=face,.level=0U,.x=0U,.y=0U},
        .bounds_center = {x, 0.0, 0.0},
        .bounds_radius_m = radius,
        .triangle_count = triangles,
        .resident_bytes = bytes,
    };
}

} // namespace

int main() {
    using namespace vice::world;
    const auto body = make_body();
    const auto pose = evaluate_planetary_body_pose(body, 946'728'000.0);
    assert(pose.has_value());

    PlanetaryTerrainBuildSettings build;
    build.resolution = 9U;
    build.skirt_depth_m = 20.0;
    build.elevation_m = [](double latitude, double longitude) {
        return 10.0 * std::sin(latitude * std::numbers::pi / 180.0) +
            2.0 * std::cos(longitude * std::numbers::pi / 180.0);
    };
    const PlanetaryTerrainTileId tile_id{
        .body=body.id,.face=PlanetaryCubeFace::positive_x,.level=0U,.x=0U,.y=0U
    };
    const auto mesh=build_planetary_terrain_tile(body,tile_id,build);
    assert(mesh);
    assert(mesh.mesh.surface_vertex_count==9U*9U);
    assert(mesh.mesh.surface_index_count==8U*8U*6U);
    assert(mesh.mesh.indices.size()>mesh.mesh.surface_index_count);
    const auto patch=make_planetary_collision_patch_candidate(body,*pose,mesh.mesh);
    assert(patch.has_value());
    assert(patch->triangle_count==8U*8U*2U);
    assert(patch->resident_bytes>0U);
    assert(patch->bounds_radius_m>0.0);

    auto invalid_mesh=mesh.mesh;
    invalid_mesh.surface_index_count++;
    assert(!make_planetary_collision_patch_candidate(body,*pose,invalid_mesh).has_value());

    std::vector<PlanetaryCollisionPatchCandidate> candidates{
        candidate(body.id,PlanetaryCubeFace::positive_x,100.0,10.0,100U,1'000U),
        candidate(body.id,PlanetaryCubeFace::negative_x,1'000.0,10.0,100U,1'000U),
        candidate(body.id,PlanetaryCubeFace::positive_y,3'000.0,10.0,100U,1'000U),
        candidate(body.id,PlanetaryCubeFace::negative_y,150.0,5.0,400U,4'000U),
    };
    PlanetaryCollisionAdmissionSettings settings;
    settings.maximum_surface_distance_m=500.0;
    settings.maximum_patch_count=4U;
    settings.maximum_triangle_count=500U;
    settings.maximum_resident_bytes=5'000U;
    const GlobalPosition focus{};
    const auto plan=plan_planetary_collision_patches(candidates,focus,settings);
    assert(plan);
    assert(plan.considered_candidates==4U);
    assert(plan.rejected_by_distance==2U);
    assert(plan.admitted_tiles.size()==2U);
    assert(plan.admitted_triangles==500U);
    assert(plan.admitted_bytes==5'000U);
    assert(plan.admitted_tiles[0].face==PlanetaryCubeFace::positive_x ||
           plan.admitted_tiles[0].face==PlanetaryCubeFace::negative_y);

    settings.maximum_patch_count=1U;
    const auto count_limited=plan_planetary_collision_patches(candidates,focus,settings);
    assert(count_limited);
    assert(count_limited.admitted_tiles.size()==1U);
    assert(count_limited.rejected_by_budget==1U);

    settings.maximum_triangle_count=99U;
    const auto triangle_limited=plan_planetary_collision_patches(candidates,focus,settings);
    assert(triangle_limited);
    assert(triangle_limited.admitted_tiles.empty());
    assert(triangle_limited.rejected_by_budget==2U);

    const auto duplicate=plan_planetary_collision_patches(
        std::array{candidates[0],candidates[0]},focus,settings
    );
    assert(!duplicate);
    settings.maximum_surface_distance_m=-1.0;
    assert(!plan_planetary_collision_patches(candidates,focus,settings));

    std::cout<<"near-field planetary collision patch bounds and budgets passed\n";
    return 0;
}
