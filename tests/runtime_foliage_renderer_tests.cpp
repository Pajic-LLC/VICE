#include <vice/runtime/foliage_renderer.hpp>

#include <array>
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

    RuntimeFoliageRenderer renderer;
    CHECK(renderer.valid());

    RuntimeFoliageRenderer invalid_renderer{RuntimeFoliageRendererSettings{
        .maximum_vertices = 2U,
        .maximum_indices = 2U,
    }};
    CHECK(!invalid_renderer.valid());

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

    const auto motion = runtime_foliage_motion_vertex_layout();
    CHECK(motion.stride == 24U);
    CHECK(motion.attributes.size() == 2U);
    CHECK(motion.attributes[0].format == vice::render::VertexFormat::float32x3);
    CHECK(motion.attributes[1].format == vice::render::VertexFormat::float32x3);
    CHECK(motion.attributes[1].offset == 12U);

    return 0;
}

#undef CHECK
