#include <vice/render/upscaler.hpp>

namespace vice::render {

std::unique_ptr<Upscaler> create_d3d12_spatial_upscaler(Device&) {
    return nullptr;
}

} // namespace vice::render
