#pragma once
#include <vice/runtime/scene.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>

namespace vice::runtime::detail {
// Called only for records made by the full catalogue decoder. Keep the
// standard meshlets/page metadata for cluster culling; v6/v7 LOD is untouched.
inline bool release_verified_static_upload_payload(CookedMeshRecord& record) {
    auto& a = record.asset;
    if (record.runtime_generated || record.path.empty() || !record.file_receipt.extent || record.static_backing ||
        !record.resource_id.valid() || a.stable_id != record.resource_id.value.bytes() ||
        a.version < render::mesh_asset_format_version_v3 || a.version > render::mesh_asset_format_version_v5 ||
        !a.virtual_geometry_proxies.hierarchy.nodes.empty() || !a.virtual_geometry_proxies.proxies.empty() ||
        a.vertices.empty() || a.indices.empty()) return false;
    float radius_squared = 0.0F;
    for (const auto& v : a.vertices) {
        const auto& p = v.position;
        radius_squared = std::max(radius_squared, p[0]*p[0] + p[1]*p[1] + p[2]*p[2]);
    }
    record.static_backing = ValidatedStaticMeshPayload{
        {a.version, a.stable_id, a.source_fingerprint, static_cast<std::uint32_t>(a.vertices.size()),
            static_cast<std::uint32_t>(a.indices.size())},
        runtime_mesh_bounding_sphere(a.vertices), std::sqrt(radius_squared)};
    // clear() retains capacity. Swap away the backing allocations.
    std::vector<render::MeshVertex>().swap(a.vertices);
    std::vector<std::uint32_t>().swap(a.indices);
    return true;
}
inline const render::MeshAsset* acquire_static_mesh_upload(
    const CookedMeshRecord& record, render::MeshAssetDecodeResult& lease, std::string* diagnostics
) {
    if (!record.static_backing) return &record.asset;
    // File replacement must not turn a formerly small mesh into an unbounded
    // allocation. Size and data come from one open handle; never publish a
    // partial upload if the exact validated backing changed or disappeared.
    lease = {};
    std::ifstream in(record.path, std::ios::binary | std::ios::ate);
    const auto n = record.file_receipt.extent;
    if (!in || n == 0U || n > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()) ||
        in.tellg() != static_cast<std::streamoff>(n) || !in.seekg(0)) {
        if (diagnostics) *diagnostics = "Static mesh backing is unavailable or changed size: " + record.path.generic_string();
        return nullptr;
    }
    {
        auto prefix = decltype(record.file_receipt.prefix){};
        if (n < prefix.size() ||
            !in.read(reinterpret_cast<char*>(prefix.data()), static_cast<std::streamsize>(prefix.size())) ||
            prefix != record.file_receipt.prefix) {
            if (diagnostics) *diagnostics = "Static mesh identity prefix changed: " + record.path.generic_string();
            return nullptr;
        }
        // Reuse the checked prefix in the exact byte stream that the decoder
        // sees. A same-size replacement cannot dispatch a different format,
        // declare oversized vertex counts or alter UUID/fingerprint first.
        std::vector<std::byte> bytes(n);
        std::copy(prefix.begin(), prefix.end(), bytes.begin());
        if (!in.read(reinterpret_cast<char*>(bytes.data()+prefix.size()), static_cast<std::streamsize>(n-prefix.size())) ||
            in.peek() != std::char_traits<char>::eof() || in.bad()) {
            if (diagnostics) *diagnostics = "Static mesh backing changed during read: " + record.path.generic_string();
            return nullptr;
        }
        lease = render::decode_mesh_asset(bytes);
    }
    if (!lease.asset) {
        if (diagnostics) *diagnostics = "Could not reload resident geometry '" +
            record.path.generic_string() + "': " + lease.diagnostics;
        return nullptr;
    }
    const auto& a = *lease.asset;
    const auto& expected = record.static_backing->identity;
    if (record.runtime_generated || a.stable_id != record.resource_id.value.bytes() ||
        a.stable_id != expected.stable_id || a.version != expected.version ||
        a.source_fingerprint != expected.source_fingerprint ||
        a.vertices.size() != expected.vertex_count || a.indices.size() != expected.index_count) {
        lease.asset.reset();
        if (diagnostics) *diagnostics = "Cooked geometry changed since validation: " + record.path.generic_string();
        return nullptr;
    }
    return &*lease.asset;
}
} // namespace vice::runtime::detail
