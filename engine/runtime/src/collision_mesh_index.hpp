#pragma once

#include <vice/render/mesh_asset.hpp>
#include <vice/rigid_body/rigid_body.hpp>
#include <vice/world/resource.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

namespace vice::runtime::detail {

// Physics needs only static collision resources, not the complete renderer
// mesh catalog. Index every cooked path by bounded header identity (still
// reject duplicates globally), then fully decode only the requested mesh.
// No render MeshAsset data is retained by this index.
class CollisionMeshIndex final {
public:
    [[nodiscard]] bool load(const std::filesystem::path& content_root) {
        records_.clear();
        diagnostics_.clear();
        const auto fail = [&](std::string message) {
            records_.clear();
            diagnostics_ = std::move(message);
            return false;
        };
        std::error_code error;
        if (content_root.empty() || !std::filesystem::is_directory(content_root, error)) {
            return fail(error
                ? "Could not inspect collision content root: " + error.message()
                : "Collision content root is not available.");
        }
        std::filesystem::recursive_directory_iterator it{
            content_root, std::filesystem::directory_options::none, error
        };
        const std::filesystem::recursive_directory_iterator end;
        if (error) return fail("Could not enumerate cooked collision mesh headers: " + error.message());
        while (it != end) {
            const bool regular = it->is_regular_file(error);
            if (error) return fail("Could not inspect cooked mesh path: " + error.message());
            if (regular && it->path().extension() == ".vmeshc") {
                auto header = render::load_mesh_asset_header(it->path());
                if (!header.header) return fail(std::move(header.diagnostics));
                const world::ResourceId id{world::PersistentId{header.header->stable_id}};
                if (!records_.emplace(id, Record{it->path(), *header.header}).second) {
                    return fail("Duplicate cooked runtime mesh stable ID `" + id.value.to_string() + "`.");
                }
            }
            it.increment(error);
            if (error) return fail("Could not enumerate cooked collision mesh headers: " + error.message());
        }
        return true;
    }

    [[nodiscard]] std::optional<rigid_body::TriangleMeshShapeDesc> load_shape(
        const world::ResourceId id
    ) {
        diagnostics_.clear();
        const auto found = records_.find(id);
        if (found == records_.end()) {
            diagnostics_ = "Cooked static collision mesh is missing: " + id.value.to_string();
            return std::nullopt;
        }
        auto decoded = render::load_mesh_asset(found->second.path);
        if (!decoded.asset) {
            diagnostics_ = "Could not decode requested static collision mesh: " + decoded.diagnostics;
            return std::nullopt;
        }
        auto& asset = *decoded.asset;
        const auto& header = found->second.header;
        if (asset.stable_id != header.stable_id || asset.version != header.version ||
            asset.source_fingerprint != header.source_fingerprint ||
            asset.vertices.size() != header.vertex_count || asset.indices.size() != header.index_count) {
            diagnostics_ = "Requested static collision mesh changed after its header was indexed.";
            return std::nullopt;
        }
        rigid_body::TriangleMeshShapeDesc shape;
        shape.vertices.reserve(asset.vertices.size());
        for (const auto& vertex : asset.vertices) {
            shape.vertices.push_back({vertex.position[0], vertex.position[1], vertex.position[2]});
        }
        shape.indices = std::move(asset.indices);
        // Preserve the existing static collision conversion semantics.
        if (shape.indices.empty()) {
            shape.indices.reserve(shape.vertices.size());
            for (std::size_t i = 0; i < shape.vertices.size(); ++i) {
                shape.indices.push_back(static_cast<std::uint32_t>(i));
            }
        }
        // The full decoded render/meshlet/proxy payload is released here;
        // only the requested triangle positions and indices reach physics.
        return shape;
    }

    [[nodiscard]] std::size_t indexed_count() const noexcept { return records_.size(); }
    [[nodiscard]] const std::string& diagnostics() const noexcept { return diagnostics_; }

private:
    struct Record {
        std::filesystem::path path;
        render::MeshAssetHeader header;
    };
    std::unordered_map<world::ResourceId, Record, world::ResourceIdHash> records_;
    std::string diagnostics_;
};

} // namespace vice::runtime::detail
