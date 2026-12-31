// Compiles the embedded planetary terrain Metal shaders and creates the HDR,
// depth and motion pipelines on a real Metal device. This guards against
// Metal-only shader or vertex-attribute defects that a mock device cannot see.
// The full planetary-terrain headless smoke cannot run on GitHub macOS runners
// because project material cooking needs DXC and Metal Shader Converter, which
// are not installed there.

#include <vice/render/rhi.hpp>
#include <vice/runtime/planetary_terrain_renderer.hpp>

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
    std::cout << "Planetary terrain Metal shaders compiled and HDR, depth and motion pipelines created\n";
    return 0;
}
