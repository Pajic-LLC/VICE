#pragma once
#include <vice/render/material_asset.hpp>
#include <string_view>

namespace vice::render::authored_tangent {
inline constexpr std::string_view source = "shaders/vice_surface_authored_tangent.hlsl";
inline constexpr std::string_view vertex_entry = "vice_surface_authored_tangent_vs";
inline constexpr std::string_view fragment_entry = "vice_surface_authored_tangent_fs";
inline constexpr std::string_view glass_entry = "vice_imported_thin_glass_authored_tangent_fs";

struct MaterialContract {
    bool valid = true;
    bool enabled = false;
    bool colored_transmission = false;
};
[[nodiscard]] constexpr MaterialContract material_contract(
    const std::uint32_t version, const std::string_view vertex,
    const std::string_view fragment) noexcept {
    if (vertex != vertex_entry && fragment != fragment_entry && fragment != glass_entry) return {};
    const bool glass = fragment == glass_entry;
    const bool paired = vertex == vertex_entry && (fragment == fragment_entry || glass);
    const bool valid = paired && (glass ? version == render_material_asset_format_version_v5 :
        (version == render_material_asset_format_version_v3 || version == render_material_asset_format_version_v5));
    return {valid, valid, valid && glass};
}
[[nodiscard]] constexpr bool mesh_material_pair(bool companion, bool enabled, bool generated) noexcept {
    return companion == enabled && (!enabled || !generated);
}
inline constexpr std::array tangent_attributes{
    VertexAttributeDesc{.semantic="TANGENT", .semantic_index=0, .shader_location=4,
        .format=VertexFormat::float32x4,.offset=0}
};
inline constexpr VertexBufferLayoutDesc tangent_layout{
    .stride=16, .step_mode=VertexStepMode::per_vertex, .step_rate=1,
    .attributes=tangent_attributes
};
}
