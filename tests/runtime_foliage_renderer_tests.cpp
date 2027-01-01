#include <vice/runtime/foliage_renderer.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "runtime_foliage_renderer_tests failed line " << __LINE__ \
                  << ": " #condition << '\n'; \
        return __LINE__; \
    } \
} while (false)

int main() {
    using namespace vice::runtime;

    CHECK(runtime_foliage_shadow_view_count == 17U);
    CHECK(runtime_foliage_camera_depth_view_index == 16U);
    CHECK(runtime_foliage_camera_depth_view_index < runtime_foliage_shadow_view_count);

    RuntimeFoliageRenderer renderer;
    CHECK(renderer.valid());

    RuntimeFoliageRenderer invalid_renderer{RuntimeFoliageRendererSettings{
        .maximum_vertices = 2U,
        .maximum_indices = 2U,
    }};
    CHECK(!invalid_renderer.valid());
    RuntimeFoliageRenderer oversized_instances{RuntimeFoliageRendererSettings{
        .maximum_vertices = 3U,
        .maximum_indices = 3U,
        .maximum_instances = 0U,
    }};
    CHECK(!oversized_instances.valid());

    const auto visible = runtime_foliage_vertex_layout();
    CHECK(visible.stride == 64U);
    CHECK(visible.attributes.size() == 5U);
    CHECK(visible.attributes[0].format == vice::render::VertexFormat::float32x3);
    CHECK(visible.attributes[1].format == vice::render::VertexFormat::float32x3);
    CHECK(visible.attributes[2].format == vice::render::VertexFormat::float32x2);
    CHECK(visible.attributes[3].format == vice::render::VertexFormat::float32x4);
    CHECK(visible.attributes[3].offset == 32U);
    CHECK(visible.attributes[4].format == vice::render::VertexFormat::float32x4);
    CHECK(visible.attributes[4].offset == 48U);

    const auto instances = runtime_foliage_instance_layout();
    CHECK(instances.stride == 80U);
    CHECK(instances.step_mode == vice::render::VertexStepMode::per_instance);
    CHECK(instances.step_rate == 1U);
    CHECK(instances.attributes.size() == 5U);
    CHECK(instances.attributes[0].format == vice::render::VertexFormat::float32x4);
    CHECK(instances.attributes[0].offset == 0U);
    CHECK(instances.attributes[4].format == vice::render::VertexFormat::float32x4);
    CHECK(instances.attributes[4].offset == 64U);

    const auto motion = runtime_foliage_motion_vertex_layout();
    CHECK(motion.stride == 24U);
    CHECK(motion.attributes.size() == 2U);
    CHECK(motion.attributes[0].format == vice::render::VertexFormat::float32x3);
    CHECK(motion.attributes[1].format == vice::render::VertexFormat::float32x3);
    CHECK(motion.attributes[1].offset == 12U);

    const std::array candidates{
        RuntimeFoliagePlacementCandidate{.stable_id = 11U, .root_world = {1.0F, 0.0F, 2.0F}, .terrain_slope_radians = 0.1F, .fertility = 1.0F},
        RuntimeFoliagePlacementCandidate{.stable_id = 12U, .root_world = {3.0F, 0.0F, 4.0F}, .terrain_slope_radians = 1.2F, .fertility = 1.0F},
        RuntimeFoliagePlacementCandidate{.stable_id = 13U, .root_world = {5.0F, 0.0F, 6.0F}, .terrain_slope_radians = 0.2F, .fertility = 0.05F},
    };
    RuntimeFoliagePopulationSettings population;
    population.seed = 42U;
    population.density_per_m2 = 1.0F;
    population.candidate_cell_area_m2 = 1.0F;
    population.maximum_slope_radians = 0.8F;
    population.minimum_fertility = 0.1F;
    const auto generated = generate_runtime_foliage_population(candidates, population);
    CHECK(generated);
    CHECK(generated.plants.size() == 1U);
    CHECK(generated.plants[0].root_world.x == 1.0F);
    CHECK(generated.plants[0].previous_root_world.x == generated.plants[0].root_world.x);
    const auto repeated = generate_runtime_foliage_population(candidates, population);
    CHECK(repeated);
    CHECK(repeated.plants.size() == generated.plants.size());
    CHECK(repeated.plants[0].heading_radians == generated.plants[0].heading_radians);
    CHECK(repeated.plants[0].scale == generated.plants[0].scale);

    RuntimeFoliageLodSettings lod;
    CHECK(runtime_foliage_lod_settings_valid(lod));
    CHECK(select_runtime_foliage_lod(10.0F, lod) == RuntimeFoliageLod::high_detail);
    CHECK(select_runtime_foliage_lod(50.0F, lod) == RuntimeFoliageLod::medium_detail);
    CHECK(select_runtime_foliage_lod(150.0F, lod) == RuntimeFoliageLod::low_detail);
    CHECK(select_runtime_foliage_lod(500.0F, lod) == RuntimeFoliageLod::culled);
    CHECK(select_runtime_foliage_lod(-1.0F, lod) == RuntimeFoliageLod::culled);

    RuntimeRealityMatrixFrame reality{};
    reality.valid = true;
    reality.unix_seconds = 1234.0;
    const std::array triangle{
        RuntimeFoliageVertex{.position = {0.0F, 0.0F, 0.0F}},
        RuntimeFoliageVertex{.position = {1.0F, 0.0F, 0.0F}},
        RuntimeFoliageVertex{.position = {0.0F, 1.0F, 0.0F}},
    };
    const std::array triangle_indices{0U, 1U, 2U};
    const std::array plants{generated.plants.front()};
    RuntimeFoliageRenderDesc ray_desc{
        .vertices = triangle,
        .indices = triangle_indices,
        .plants = plants,
        .lod_settings = lod,
        .camera_position_world = {0.0F, 0.0F, 0.0F},
    };
    const auto ray_geometry = build_runtime_foliage_ray_tracing_geometry(reality, ray_desc);
    CHECK(ray_geometry);
    CHECK(ray_geometry.positions.size() == 3U);
    CHECK(ray_geometry.indices.size() == 3U);
    CHECK(ray_geometry.source_fingerprint != 0U);
    CHECK(std::isfinite(ray_geometry.positions[0].x));
    const auto repeated_ray_geometry = build_runtime_foliage_ray_tracing_geometry(reality, ray_desc);
    CHECK(repeated_ray_geometry);
    CHECK(repeated_ray_geometry.source_fingerprint == ray_geometry.source_fingerprint);

    const std::array medium_mesh{
        RuntimeFoliageVertex{.position = {0.0F, 0.0F, 0.0F}},
        RuntimeFoliageVertex{.position = {1.0F, 0.0F, 0.0F}},
        RuntimeFoliageVertex{.position = {1.0F, 1.0F, 0.0F}},
        RuntimeFoliageVertex{.position = {0.0F, 1.0F, 0.0F}},
    };
    const std::array medium_indices{0U, 1U, 2U, 0U, 2U, 3U};
    const std::array low_mesh{
        RuntimeFoliageVertex{.position = {0.0F, 0.0F, 0.0F}},
        RuntimeFoliageVertex{.position = {0.5F, 0.0F, 0.0F}},
        RuntimeFoliageVertex{.position = {0.0F, 0.5F, 0.0F}},
    };
    const std::array low_indices{0U, 1U, 2U};
    std::array lod_plants{
        generated.plants.front(),
        generated.plants.front(),
        generated.plants.front(),
        generated.plants.front(),
    };
    lod_plants[0].root_world = {10.0F, 0.0F, 0.0F};
    lod_plants[1].root_world = {50.0F, 0.0F, 0.0F};
    lod_plants[2].root_world = {150.0F, 0.0F, 0.0F};
    lod_plants[3].root_world = {500.0F, 0.0F, 0.0F};
    ray_desc.medium_detail_vertices = medium_mesh;
    ray_desc.medium_detail_indices = medium_indices;
    ray_desc.low_detail_vertices = low_mesh;
    ray_desc.low_detail_indices = low_indices;
    ray_desc.plants = lod_plants;
    const auto mixed_lod_geometry = build_runtime_foliage_ray_tracing_geometry(reality, ray_desc);
    CHECK(mixed_lod_geometry);
    CHECK(mixed_lod_geometry.positions.size() == 10U);
    CHECK(mixed_lod_geometry.indices.size() == 12U);

    return 0;
}

#undef CHECK
