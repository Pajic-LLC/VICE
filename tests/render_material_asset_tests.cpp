#include <vice/render/material_asset.hpp>
#include <vice/tools/render_material_cooker.hpp>

#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

namespace {

bool nearly_equal(const float left, const float right) {
    return std::abs(left - right) < 0.0001F;
}

} // namespace

int main() {
    using namespace vice;

    const std::string source_v1 =
        "vice-render-material 1\n"
        "id 70000000-0000-4000-8000-000000000001\n"
        "shader \"shaders/surface.hlsl\"\n"
        "vertex surface_vs\n"
        "fragment surface_fs\n"
        "base_color 0.2 0.4 0.8 1\n";

    const auto parsed_v1 = tools::render_material_cooker::parse_source_manifest(source_v1);
    assert(parsed_v1.source.has_value());
    assert(parsed_v1.source->version == tools::render_material_cooker::render_material_source_format_version_v1);

    const auto cooked_v1 = tools::render_material_cooker::cook(
        *parsed_v1.source,
        "surface.shaders/vertex/shader.vice.json",
        "surface.shaders/fragment/shader.vice.json"
    );
    assert(cooked_v1.success);
    const auto decoded_v1 = render::decode_render_material_asset(cooked_v1.bytes);
    assert(decoded_v1.asset.has_value());
    assert(decoded_v1.asset->version == render::render_material_asset_format_version_v1);
    assert(nearly_equal(decoded_v1.asset->base_color.blue, 0.8F));
    assert(!render::valid_texture_id(decoded_v1.asset->base_color_texture));
    assert(!render::render_material_uses_gpu_scene_pbr(decoded_v1.asset->version));

    const std::string source_v2 =
        "vice-render-material 2\n"
        "id 70000000-0000-4000-8000-000000000002\n"
        "shader \"shaders/pbr.hlsl\"\n"
        "vertex pbr_vs\n"
        "fragment pbr_fs\n"
        "base_color 0.9 0.8 0.7 1\n"
        "metallic 0.35\n"
        "roughness 0.42\n"
        "base_color_texture 71000000-0000-4000-8000-000000000001\n"
        "sampler linear linear linear repeat mirror clamp 8\n";

    const auto parsed_v2 = tools::render_material_cooker::parse_source_manifest(source_v2);
    assert(parsed_v2.source.has_value());
    assert(parsed_v2.source->version == tools::render_material_cooker::render_material_source_format_version_v2);
    assert(nearly_equal(parsed_v2.source->metallic, 0.35F));
    assert(nearly_equal(parsed_v2.source->roughness, 0.42F));
    assert(parsed_v2.source->max_anisotropy == 8U);

    const auto cooked_v2 = tools::render_material_cooker::cook(
        *parsed_v2.source,
        "pbr.shaders/vertex/shader.vice.json",
        "pbr.shaders/fragment/shader.vice.json"
    );
    assert(cooked_v2.success);
    const auto decoded_v2 = render::decode_render_material_asset(cooked_v2.bytes);
    assert(decoded_v2.asset.has_value());
    assert(decoded_v2.asset->version == render::render_material_asset_format_version_v2);
    assert(nearly_equal(decoded_v2.asset->metallic, 0.35F));
    assert(nearly_equal(decoded_v2.asset->roughness, 0.42F));
    assert(render::valid_texture_id(decoded_v2.asset->base_color_texture));
    assert(decoded_v2.asset->min_filter == render::Filter::linear);
    assert(decoded_v2.asset->address_u == render::AddressMode::repeat);
    assert(decoded_v2.asset->address_v == render::AddressMode::mirrored_repeat);
    assert(decoded_v2.asset->address_w == render::AddressMode::clamp_to_edge);
    assert(decoded_v2.asset->max_anisotropy == 8U);
    assert(!render::render_material_uses_gpu_scene_pbr(decoded_v2.asset->version));

    const std::string source_v3 =
        "vice-render-material 3\n"
        "id 70000000-0000-4000-8000-000000000004\n"
        "shader \"shaders/pbr_v3.hlsl\"\n"
        "vertex pbr_vs\n"
        "fragment pbr_fs\n"
        "base_color 0.8 0.7 0.6 1\n"
        "metallic 0.2\n"
        "roughness 0.45\n"
        "base_color_texture 71000000-0000-4000-8000-000000000001\n"
        "normal_texture 71000000-0000-4000-8000-000000000002\n"
        "orm_texture 71000000-0000-4000-8000-000000000003\n"
        "emissive_texture 71000000-0000-4000-8000-000000000004\n"
        "normal_scale 0.75\n"
        "emissive_color 1.5 0.4 0.2\n"
        "emissive_intensity 3.0\n"
        "sampler linear linear linear repeat repeat repeat 8\n";

    const auto parsed_v3 = tools::render_material_cooker::parse_source_manifest(source_v3);
    assert(parsed_v3.source.has_value());
    assert(parsed_v3.source->version == tools::render_material_cooker::render_material_source_format_version_v3);
    const auto cooked_v3 = tools::render_material_cooker::cook(
        *parsed_v3.source,
        "pbr_v3.shaders/vertex/shader.vice.json",
        "pbr_v3.shaders/fragment/shader.vice.json"
    );
    assert(cooked_v3.success);
    const auto decoded_v3 = render::decode_render_material_asset(cooked_v3.bytes);
    assert(decoded_v3.asset.has_value());
    assert(decoded_v3.asset->version == render::render_material_asset_format_version_v3);
    assert(render::valid_texture_id(decoded_v3.asset->normal_texture));
    assert(render::valid_texture_id(decoded_v3.asset->orm_texture));
    assert(render::valid_texture_id(decoded_v3.asset->emissive_texture));
    assert(nearly_equal(decoded_v3.asset->normal_scale, 0.75F));
    assert(nearly_equal(decoded_v3.asset->emissive_color.red, 1.5F));
    assert(nearly_equal(decoded_v3.asset->emissive_intensity, 3.0F));
    assert(!render::render_material_uses_gpu_scene_pbr(decoded_v3.asset->version));

    const std::string source_v4 =
        "vice-render-material 4\n"
        "id 70000000-0000-4000-8000-000000000006\n"
        "shader \"shaders/vice_gpu_pbr_surface.hlsl\"\n"
        "vertex vice_gpu_pbr_vs\n"
        "fragment vice_gpu_pbr_fs\n"
        "base_color 0.7 0.8 0.9 1\n"
        "metallic 0.4\n"
        "roughness 0.3\n"
        "base_color_texture 71000000-0000-4000-8000-000000000001\n"
        "normal_texture 71000000-0000-4000-8000-000000000002\n"
        "orm_texture 71000000-0000-4000-8000-000000000003\n"
        "emissive_texture 71000000-0000-4000-8000-000000000004\n"
        "normal_scale 1\n"
        "emissive_color 0.2 0.3 0.4\n"
        "emissive_intensity 2\n"
        "sampler linear linear linear repeat repeat repeat 8\n";

    const auto parsed_v4 = tools::render_material_cooker::parse_source_manifest(source_v4);
    assert(parsed_v4.source.has_value());
    assert(parsed_v4.source->version == tools::render_material_cooker::render_material_source_format_version_v4);
    const auto cooked_v4 = tools::render_material_cooker::cook(
        *parsed_v4.source,
        "gpu_pbr.shaders/vertex/shader.vice.json",
        "gpu_pbr.shaders/fragment/shader.vice.json"
    );
    assert(cooked_v4.success);
    const auto decoded_v4 = render::decode_render_material_asset(cooked_v4.bytes);
    assert(decoded_v4.asset.has_value());
    assert(decoded_v4.asset->version == render::render_material_asset_format_version_v4);
    assert(render::render_material_uses_gpu_scene_pbr(decoded_v4.asset->version));
    assert(nearly_equal(decoded_v4.asset->metallic, 0.4F));
    assert(render::valid_texture_id(decoded_v4.asset->normal_texture));

    const std::string incompatible_v4 =
        "vice-render-material 4\n"
        "id 70000000-0000-4000-8000-000000000007\n"
        "shader \"shaders/custom.hlsl\"\n"
        "vertex custom_vs\n"
        "fragment custom_fs\n"
        "base_color 1 1 1 1\n"
        "metallic 0\n"
        "roughness 1\n"
        "base_color_texture 71000000-0000-4000-8000-000000000001\n"
        "normal_texture 71000000-0000-4000-8000-000000000002\n"
        "orm_texture 71000000-0000-4000-8000-000000000003\n"
        "emissive_texture 71000000-0000-4000-8000-000000000004\n"
        "normal_scale 1\n"
        "emissive_color 0 0 0\n"
        "emissive_intensity 0\n"
        "sampler linear linear linear repeat repeat repeat 1\n";
    assert(!tools::render_material_cooker::parse_source_manifest(incompatible_v4).source.has_value());

    auto transparent_source = incompatible_v4;
    transparent_source.replace(0U, std::string{"vice-render-material 4"}.size(), "vice-render-material 5");
    transparent_source.replace(transparent_source.find("base_color 1 1 1 1"),
                               std::string{"base_color 1 1 1 1"}.size(), "base_color 1 1 1 0.25");
    const auto parsed_transparent = tools::render_material_cooker::parse_source_manifest(transparent_source);
    assert(parsed_transparent.source.has_value());
    const auto cooked_transparent = tools::render_material_cooker::cook(
        *parsed_transparent.source,
        "glass.shaders/vertex/shader.vice.json",
        "glass.shaders/fragment/shader.vice.json"
    );
    assert(cooked_transparent.success);
    const auto decoded_transparent = render::decode_render_material_asset(cooked_transparent.bytes);
    assert(decoded_transparent.asset.has_value());
    assert(render::render_material_uses_alpha_blending(decoded_transparent.asset->version));
    assert(!render::render_material_uses_gpu_scene_pbr(decoded_transparent.asset->version));
    assert(!render::render_material_uses_alpha_blending(decoded_v4.asset->version));
    assert(nearly_equal(decoded_transparent.asset->base_color.alpha, 0.25F));


    auto room_source = transparent_source;
    const auto replace_text = [](std::string& text, const std::string& old_text, const std::string& next_text) {
        const auto offset = text.find(old_text);
        assert(offset != std::string::npos);
        text.replace(offset, old_text.size(), next_text);
    };
    replace_text(room_source, "shaders/custom.hlsl", "shaders/vice_surface_v3.hlsl");
    replace_text(room_source, "vertex custom_vs", "vertex vice_surface_vs");
    replace_text(room_source, "fragment custom_fs", "fragment vice_window_room_fs");
    const auto parse_room = tools::render_material_cooker::parse_source_manifest;
    assert(!parse_room(room_source).source);
    assert(!parse_room(transparent_source + "window_room_seed 17\n").source);
    const std::string room_fields = "window_room_depth_ratio 1.75\nwindow_room_seed 43210\n";
    const auto room = parse_room(room_source + room_fields);
    assert(room.source);
    const auto cooked_room = tools::render_material_cooker::cook(
        *room.source, "rooms/vertex/shader.vice.json", "rooms/fragment/shader.vice.json"
    );
    assert(cooked_room.success);
    const auto decoded_room = render::decode_render_material_asset(cooked_room.bytes);
    assert(decoded_room.asset);
    assert(render::render_material_uses_alpha_blending(decoded_room.asset->version));
    assert(nearly_equal(decoded_room.asset->metallic * 3.75F + .25F, 1.75F));
    assert(std::lround(decoded_room.asset->emissive_color.alpha * 65535.0F) == 43210L);
    assert(nearly_equal(decoded_transparent.asset->emissive_color.alpha, 1.0F));
    assert(nearly_equal(decoded_transparent.asset->metallic, 0.0F));
    assert(!parse_room(room_source + "window_room_depth_ratio 4.1\nwindow_room_seed 1\n").source);
    assert(!parse_room(room_source + "window_room_depth_ratio .3\nwindow_room_seed 65536\n").source);
    assert(!parse_room(room_source + "window_room_depth_ratio .3\nwindow_room_seed -1\n").source);
    assert(!parse_room(room_source + room_fields + "window_room_seed 1\n").source);
    for (const auto& boundary : {"window_room_depth_ratio .25\nwindow_room_seed 0\n",
                                 "window_room_depth_ratio 4\nwindow_room_seed 65535\n"}) {
        assert(parse_room(room_source + boundary).source);
    }

    const std::string incomplete_v3 =
        "vice-render-material 3\n"
        "id 70000000-0000-4000-8000-000000000005\n"
        "shader \"shaders/pbr.hlsl\"\n"
        "vertex pbr_vs\n"
        "fragment pbr_fs\n"
        "base_color 1 1 1 1\n"
        "metallic 0\n"
        "roughness 1\n"
        "base_color_texture 71000000-0000-4000-8000-000000000001\n"
        "normal_texture 71000000-0000-4000-8000-000000000002\n"
        "orm_texture 71000000-0000-4000-8000-000000000003\n"
        "normal_scale 1\n"
        "emissive_color 1 1 1\n"
        "emissive_intensity 1\n"
        "sampler linear linear linear repeat repeat repeat 1\n";
    assert(!tools::render_material_cooker::parse_source_manifest(incomplete_v3).source.has_value());

    const auto cooked_v2_again = tools::render_material_cooker::cook(
        *parsed_v2.source,
        "pbr.shaders/vertex/shader.vice.json",
        "pbr.shaders/fragment/shader.vice.json"
    );
    assert(cooked_v2_again.success);
    assert(cooked_v2_again.bytes == cooked_v2.bytes);

    auto corrupted = cooked_v2.bytes;
    corrupted.back() ^= std::byte{0x01U};
    assert(!render::decode_render_material_asset(corrupted).asset.has_value());

    const std::string missing_texture =
        "vice-render-material 2\n"
        "id 70000000-0000-4000-8000-000000000003\n"
        "shader \"shaders/pbr.hlsl\"\n"
        "vertex pbr_vs\n"
        "fragment pbr_fs\n"
        "base_color 1 1 1 1\n"
        "metallic 0\n"
        "roughness 1\n"
        "sampler linear linear linear repeat repeat repeat 1\n";
    assert(!tools::render_material_cooker::parse_source_manifest(missing_texture).source.has_value());

    const std::string bad_sampler =
        "vice-render-material 2\n"
        "id 70000000-0000-4000-8000-000000000003\n"
        "shader \"shaders/pbr.hlsl\"\n"
        "vertex pbr_vs\n"
        "fragment pbr_fs\n"
        "base_color 1 1 1 1\n"
        "metallic 0\n"
        "roughness 1\n"
        "base_color_texture 71000000-0000-4000-8000-000000000001\n"
        "sampler nearest nearest nearest repeat repeat repeat 4\n";
    assert(!tools::render_material_cooker::parse_source_manifest(bad_sampler).source.has_value());

    render::RenderMaterialAsset unsafe = *decoded_v2.asset;
    unsafe.vertex_shader_manifest = "../escape/shader.vice.json";
    assert(!render::encode_render_material_asset(unsafe));

    // Opt-in indexed leaf codec retains the legacy binary layout and rejects
    // any competing metallic/alpha/custom-shader interpretation in both paths.
#define CHECK_FOLIAGE(condition) do { \
    if (!(condition)) { std::cerr << "Foliage asset check: " #condition << '\n'; return 1; } \
} while (false)
    auto source_v6 = source_v4;
    replace_text(source_v6, "vice-render-material 4", "vice-render-material 6");
    replace_text(source_v6, "metallic 0.4", "metallic 0");
    const auto parsed_v6 = tools::render_material_cooker::parse_source_manifest(source_v6);
    CHECK_FOLIAGE(parsed_v6.source && parsed_v6.source->version == 6U);
    const auto cooked_v6 = tools::render_material_cooker::cook(*parsed_v6.source,
        "gpu_pbr.shaders/vertex/shader.vice.json", "gpu_pbr.shaders/fragment/shader.vice.json");
    CHECK_FOLIAGE(cooked_v6.success && cooked_v6.bytes.size() == cooked_v4.bytes.size());
    const auto decoded_v6 = render::decode_render_material_asset(cooked_v6.bytes);
    CHECK_FOLIAGE(decoded_v6.asset && render::render_material_uses_opaque_thin_foliage(decoded_v6.asset->version));
    CHECK_FOLIAGE(render::render_material_uses_gpu_scene_pbr(decoded_v6.asset->version));
    CHECK_FOLIAGE(!render::render_material_uses_alpha_blending(decoded_v6.asset->version));
    CHECK_FOLIAGE(decoded_v6.asset->metallic == 0.0F && decoded_v6.asset->base_color.alpha == 1.0F);
    CHECK_FOLIAGE(!render::render_material_uses_opaque_thin_foliage(4U));
    auto wrong = source_v6;
    replace_text(wrong, "metallic 0", "metallic .3");
    CHECK_FOLIAGE(!tools::render_material_cooker::parse_source_manifest(wrong).source);
    wrong = source_v6;
    replace_text(wrong, "base_color 0.7 0.8 0.9 1", "base_color 0.7 0.8 0.9 .3");
    CHECK_FOLIAGE(!tools::render_material_cooker::parse_source_manifest(wrong).source);
    wrong = source_v6;
    replace_text(wrong, "shaders/vice_gpu_pbr_surface.hlsl", "shaders/custom.hlsl");
    CHECK_FOLIAGE(!tools::render_material_cooker::parse_source_manifest(wrong).source);
    auto wrong_asset = *decoded_v6.asset;
    wrong_asset.metallic = 0.5F;
    CHECK_FOLIAGE(!render::encode_render_material_asset(wrong_asset));
    wrong_asset = *decoded_v6.asset;
    wrong_asset.base_color.alpha = 0.5F;
    CHECK_FOLIAGE(!render::encode_render_material_asset(wrong_asset));
    const auto reencoded_v4 = render::encode_render_material_asset(*decoded_v4.asset);
    CHECK_FOLIAGE(reencoded_v4 && reencoded_v4.bytes == cooked_v4.bytes);
    std::cout << "PASS V6 opaque indexed foliage source/codec and unchanged V4 roundtrip\n";
#undef CHECK_FOLIAGE
    return 0;
}
