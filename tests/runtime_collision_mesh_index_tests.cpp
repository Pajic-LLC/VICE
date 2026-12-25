#include "../engine/runtime/src/collision_mesh_index.hpp"
#include <vice/tools/mesh_cooker.hpp>
#ifdef VICE_TEST_ACTUAL_COLLISION_RESET
#include <vice/jobs/jobs.hpp>
#include <vice/rigid_body/authored_simulation.hpp>
#include <vice/runtime/runtime.hpp>
#include <vice/tools/world_cooker.hpp>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <vector>

namespace {
using namespace vice;
namespace fs = std::filesystem;
constexpr std::string_view terrain_id = "91000000-0000-4000-8000-000000000012";
constexpr std::string_view other_id = "91000000-0000-4000-8000-000000000013";
constexpr std::string_view v7_id = "91000000-0000-4000-8000-000000000014";
constexpr std::string_view terrain_entity = "91000000-0000-4000-8000-000000000011";

void require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "Collision mesh index test failed: " << message << '\n';
    std::exit(1);
}

world::PersistentId id(std::string_view text) {
    const auto parsed = world::PersistentId::parse(text);
    require(parsed.has_value(), "fixture ID parses");
    return *parsed;
}

void write(const fs::path& path, const std::vector<std::byte>& bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream stream{path, std::ios::binary | std::ios::trunc};
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    require(static_cast<bool>(stream), "write fixture");
}

std::vector<std::byte> cook(std::string_view requested_id, bool v7) {
    const auto parsed = tools::mesh_cooker::parse_source_manifest(
        "vice-mesh-source 1\nname terrain\nid " + std::string{requested_id} +
        "\ncollision triangle_mesh\n"
        "vertex 0 0 0 1 1 1\n"
        "vertex 0 0 2 1 1 1\n"
        "vertex 2 2 2 1 1 1\n"
        "vertex 2 2 0 1 1 1\n"
        "triangle 0 1 2\ntriangle 0 2 3\n");
    require(parsed.source.has_value(), "fixture terrain source parses");
    auto source = *parsed.source;
    source.build_virtual_geometry_proxies = v7;
    auto result = tools::mesh_cooker::cook(source);
    require(result.success, "real canonical mesh cooker creates fixture");
    return std::move(result.bytes);
}

void same_shape(const rigid_body::TriangleMeshShapeDesc& actual, const render::MeshAsset& expected) {
    require(actual.vertices.size() == expected.vertices.size() && actual.indices == expected.indices,
        "exact original vertex/index cardinality and triangle winding");
    for (std::size_t i = 0; i < actual.vertices.size(); ++i) {
        const auto& a = actual.vertices[i];
        const auto& b = expected.vertices[i];
        require(a.x == b.position[0] && a.y == b.position[1] && a.z == b.position[2],
            "exact original vertex positions");
    }
}

#ifdef VICE_TEST_ACTUAL_COLLISION_RESET
void test_actual_reset(const fs::path& root) {
    const auto parsed = tools::world_cooker::parse_source_manifest(
        "vice-world-source 1\nregion 7 70 1000000000000 0 0 0 0 0 full none\n"
        "resource 91000000-0000-4000-8000-000000000012\n"
        "entity 91000000-0000-4000-8000-000000000011 spatial 1000000000002 3 0 7 "
        "transform 0 0 0 1 2 1 1 resource static_collision_mesh 91000000-0000-4000-8000-000000000012\n");
    require(parsed.snapshot.has_value(), "static collision world parses");
    world::World terrain;
    require(terrain.restore(*parsed.snapshot), "static collision world restores");
    jobs::Scheduler jobs{jobs::SchedulerConfig{.worker_count = 1}};
    rigid_body::AuthoredSimulation simulation;
    std::string diagnostics;
    require(runtime::reset_project_physics(terrain, root, jobs, simulation, diagnostics),
        "actual runtime collision reset ignores unrelated broken render payload");
    const world::GlobalPosition origin{1000000000004, 8, 1};
    const auto hit = simulation.raycast_solid({7}, origin, {0,-1,0}, 10);
    require(hit && hit->entity == id(terrain_entity) && std::abs(hit->point.y - 4) < 0.0001,
        "actual physics ray intersects exact sloped geometry with region and authored scale");
    const auto ignored = simulation.raycast_solid({7}, origin, {0,-1,0}, 10, id(terrain_entity));
    require(ignored && ignored->entity.is_nil(), "actual collision exclusion still works");
    const auto fail_path = root / "terrain.vmeshc";
    const auto saved = cook(terrain_id, false);
    auto broken = saved;
    broken.back() ^= std::byte{1};
    write(fail_path, broken);
    require(!runtime::reset_project_physics(terrain, root, jobs, simulation, diagnostics) &&
        diagnostics.find("Could not decode requested static collision mesh") != std::string::npos,
        "actual runtime rejects corrupt requested collision payload");
    fs::remove(fail_path);
    require(!runtime::reset_project_physics(terrain, root, jobs, simulation, diagnostics) &&
        diagnostics.find("Missing static collision mesh") != std::string::npos,
        "actual runtime rejects missing requested collision asset");
    write(fail_path, saved);
    write(root / "duplicate.vmeshc", saved);
    require(!runtime::reset_project_physics(terrain, root, jobs, simulation, diagnostics) &&
        diagnostics.find("Duplicate cooked runtime mesh stable ID") != std::string::npos,
        "actual runtime retains global duplicate ID rejection");
    fs::remove(root / "duplicate.vmeshc");
    require(terrain.clear_resource_reference(*terrain.find(id(terrain_entity)), world::ResourceRole::static_collision_mesh),
        "remove only collision fixture reference");
    require(runtime::reset_project_physics(terrain, root / "missing-content", jobs, simulation, diagnostics),
        "world without static meshes still does not index content");
}
#endif
} // namespace

int main() {
    const auto root = fs::temp_directory_path() /
        ("vice-collision-index-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    require(fs::create_directory(root), "fresh test directory");
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
    const auto terrain = cook(terrain_id, false);
    const auto v7_mesh = cook(v7_id, true);
    auto unrelated = cook(other_id, false);
    // Valid header, deliberately invalid payload: indexing all identities
    // must not accidentally decode this unrequested render-only mesh.
    unrelated.back() ^= std::byte{1};
    write(root / "terrain.vmeshc", terrain);
    write(root / "geometry" / "detail.vmeshc", v7_mesh);
    write(root / "render-only.vmeshc", unrelated);
    const auto h5 = render::load_mesh_asset_header(root / "terrain.vmeshc");
    const auto h7 = render::load_mesh_asset_header(root / "geometry" / "detail.vmeshc");
    require(h5.header && h5.header->version == 5U && h5.header->stable_id == id(terrain_id).bytes(),
        "bounded v5 header identity");
    require(h7.header && h7.header->version == 7U && h7.header->stable_id == id(v7_id).bytes(),
        "bounded v7 header identity");
    require(!render::load_mesh_asset(root / "render-only.vmeshc").asset, "unrelated fixture payload really corrupt");

    runtime::detail::CollisionMeshIndex index;
    require(index.load(root) && index.indexed_count() == 3, "index all identities without full unrelated mesh decode");
    for (const auto& [resource, path] : {
        std::pair{terrain_id, root / "terrain.vmeshc"},
        std::pair{v7_id, root / "geometry" / "detail.vmeshc"}
    }) {
        const auto exact = render::load_mesh_asset(path);
        const auto shape = index.load_shape(world::ResourceId{id(resource)});
        require(exact.asset.has_value() && shape.has_value(), "requested original geometry fully decoded");
        same_shape(*shape, *exact.asset);
    }
    require(!index.load_shape(world::ResourceId{id(other_id)}) &&
        index.diagnostics().find("Could not decode requested static collision mesh") != std::string::npos,
        "requesting corrupt payload still invokes complete canonical decoder");
    require(!index.load_shape(world::ResourceId{id("91000000-0000-4000-8000-000000000099")}),
        "missing collision ID rejected");
    write(root / "terrain.vmeshc", v7_mesh);
    require(!index.load_shape(world::ResourceId{id(terrain_id)}) &&
        index.diagnostics().find("changed after") != std::string::npos,
        "stale indexed identity cannot select different geometry");
    write(root / "terrain.vmeshc", terrain);

    write(root / "duplicate.vmeshc", unrelated);
    require(!index.load(root) && index.indexed_count() == 0 &&
        index.diagnostics().find("Duplicate cooked runtime mesh stable ID") != std::string::npos,
        "duplicate stable ID in unrequested meshes rejected, partial index cleared");
    fs::remove(root / "duplicate.vmeshc");
    for (int variant = 0; variant < 5; ++variant) {
        auto bad = terrain;
        if (variant == 0) bad[0] = std::byte{0};
        if (variant == 1) bad[8] = std::byte{0xff};
        if (variant == 2) std::fill(bad.begin() + 28, bad.begin() + 44, std::byte{0});
        if (variant == 3) bad.resize(43);
        if (variant == 4) bad.resize(44);
        write(root / "bad.vmeshc", bad);
        require(!render::load_mesh_asset_header(root / "bad.vmeshc").header && !index.load(root) &&
            index.indexed_count() == 0, "invalid header/extent rejected without partial index");
    }
    fs::remove(root / "bad.vmeshc");
    require(index.load(root) && index.indexed_count() == 3, "rebuild clean header index after failure");
    std::cout << "PASS bounded v5/v7 header-only index, exact selected triangle payloads, global duplicate IDs, missing/corrupt requested assets, changed identity, malformed headers\n";
#ifdef VICE_TEST_ACTUAL_COLLISION_RESET
    test_actual_reset(root);
    std::cout << "PASS actual physics reset, sloped terrain ray, authored scale, large-region origin, missing/corrupt/duplicate failures and lazy no-collider path\n";
#endif
}
