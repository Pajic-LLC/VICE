#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>
#include <vice/world/resource.hpp>

struct cgltf_data;
struct cgltf_mesh;

namespace vice::tools {
// CPU/source intake for ordinary V3 opaque forward materials. No renderer,
// skin-weight, cooked archive, or game-module ABI changes are required.
class RigPbrImport {
public:
    explicit RigPbrImport(world::ResourceId seed) : seed_(seed) {}
    bool prepare(const cgltf_data &, const cgltf_mesh &, world::ResourceId &material,
                 bool &requires_uv0, bool &requires_normal_frame, std::string *diagnostics);
    bool write_sources(const std::filesystem::path &, std::string *diagnostics) const;
    [[nodiscard]] std::vector<world::ResourceId> materials() const;
private:
    struct Source {
        world::ResourceId material;
        bool uv0 = false, normal_frame = false;
        std::map<std::filesystem::path, std::string> files;
    };
    world::ResourceId seed_;
    std::map<std::size_t, Source> sources_;
    // Charge each input role decode, even when authored images are shared.
    std::size_t input_pixels_ = 0, output_pixels_ = 0;
};
} // namespace vice::tools
