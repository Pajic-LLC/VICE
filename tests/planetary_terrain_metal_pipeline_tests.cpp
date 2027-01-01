// Compiles the embedded planetary terrain Metal shaders and creates the HDR,
// depth and motion pipelines on a real Metal device. This guards against
// Metal-only shader or vertex-attribute defects that a mock device cannot see.
// The full planetary-terrain headless smoke cannot run on GitHub macOS runners
// because project material cooking needs DXC and Metal Shader Converter, which
// are not installed there.

#include <vice/render/rhi.hpp>
#include <vice/runtime/planetary_terrain_renderer.hpp>
#include <vice/runtime/water_surface_renderer.hpp>
#include <vice/runtime/foliage_renderer.hpp>

#include <iostream>
#include <string>

int main() {
    auto device = vice::render::Device::create();
    if (device == nullptr) {
        std::cerr << "Could not create a render device for the planetary terrain Metal pipeline test\n";
        return 1;
    }
    if (device->backend() != vice::render::Backend::metal) {
        std::cerr << "Planetary terrain Metal pipeline test requires the Metal backend\n";
        return 1;
    }

    vice::runtime::PlanetaryTerrainRenderer renderer;
    std::string diagnostics;
    if (!renderer.initialize(*device, vice::render::TextureFormat::rgba16_float, &diagnostics)) {
        std::cerr << "Planetary terrain Metal pipeline initialization failed: " << diagnostics << '\n';
        return 1;
    }
    if (!renderer.valid()) {
        std::cerr << "Planetary terrain renderer is not valid after Metal initialization\n";
        return 1;
    }
    vice::runtime::RuntimeWaterSurfaceRenderer water_renderer{16U};
    if (!water_renderer.initialize(
            *device, vice::render::TextureFormat::rgba16_float, &diagnostics
        )) {
        std::cerr << "Water surface Metal shader/pipeline initialization failed: " << diagnostics << '\n';
        return 1;
    }
    if (!water_renderer.valid()) {
        std::cerr << "Water surface renderer is not valid after Metal initialization\n";
        return 1;
    }
    vice::runtime::RuntimeFoliageRenderer foliage_renderer;
    if (!foliage_renderer.initialize(
            *device, vice::render::TextureFormat::rgba16_float, &diagnostics
        )) {
        std::cerr << "Foliage Metal shader/pipeline initialization failed: " << diagnostics << '\\n';
        return 1;
    }
    if (!foliage_renderer.valid()) {
        std::cerr << "Foliage renderer is not valid after Metal initialization\\n";
        return 1;
    }
    std::cout << "Planetary terrain, water and foliage Metal shaders compiled; HDR, depth and motion pipelines created\\n";
    return 0;
}
