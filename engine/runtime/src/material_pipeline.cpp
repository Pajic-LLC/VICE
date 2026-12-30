#include <vice/render/material_environment_bindings.hpp>
#include "material_pipeline.hpp"
#include <vice/render/authored_tangent_material.hpp>
#include "builtin_shader_paths.hpp"
#include "texture_pipeline.hpp"

#include <vice/render/material_asset.hpp>
#include <vice/render/shader_asset.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace vice::runtime {
namespace {

struct MaterialConstants {
    float base_color[4]{};
    float metallic = 0.0F;
    float roughness = 1.0F;
    float normal_scale = 1.0F;
    float emissive_intensity = 0.0F;
    float emissive_color[4]{};
};

static_assert(sizeof(MaterialConstants) == 48U);

[[nodiscard]] bool valid_v1_resources(
    const render::ShaderModule& module,
    const std::uint32_t required_binding
) noexcept {
    bool required_found = false;
    for (const auto& resource : module.resources()) {
        if (resource.register_class != render::ShaderRegisterClass::constant_buffer ||
            resource.space != 0U || (resource.binding != 0U && resource.binding != 1U) ||
            resource.count != 1U || resource.unbounded) {
            return false;
        }
        if (resource.binding == required_binding) required_found = true;
    }
    return required_found;
}

[[nodiscard]] bool valid_v2_vertex_resources(const render::ShaderModule& module) noexcept {
    return valid_v1_resources(module, 0U);
}

struct FragmentResourceContract {
    bool valid = false;
    std::uint32_t directional_shadow_cascade_count = 0;
    std::uint32_t shadow_texture_binding_base = 1U;
    std::uint32_t point_shadow_light_capacity = 0U;
    std::uint32_t point_shadow_texture_binding_base = 5U;
    std::uint32_t environment_source_count = 0U;
    std::uint32_t environment_brdf_mask = 0U;
};

[[nodiscard]] FragmentResourceContract v2_fragment_resource_contract(
    const render::ShaderModule& module
) noexcept {
    bool material_constants = false;
    bool base_color_texture = false;
    bool base_color_sampler = false;
    std::array<bool, runtime_shadow_cascade_count> shadow_textures{};
    std::array<bool, runtime_point_shadow_light_count * runtime_point_shadow_face_count> point_shadow_textures{};
    bool shadow_sampler = false;
    for (const auto& resource : module.resources()) {
        if (resource.space != 0U || resource.count != 1U || resource.unbounded) return {};
        switch (resource.register_class) {
        case render::ShaderRegisterClass::constant_buffer:
            if (resource.binding != 0U && resource.binding != 1U) return {};
            if (resource.binding == 1U) material_constants = true;
            break;
        case render::ShaderRegisterClass::shader_resource:
            if (resource.binding == 0U) {
                base_color_texture = true;
            } else if (resource.binding >= 1U &&
                resource.binding <= runtime_shadow_cascade_count) {
                shadow_textures[resource.binding - 1U] = true;
            } else if (resource.binding >= 5U && resource.binding <
                5U + runtime_point_shadow_light_count * runtime_point_shadow_face_count) {
                point_shadow_textures[resource.binding - 5U] = true;
            } else if (resource.binding == 17U) {
                // Optional direct-material ambient-occlusion visibility.
            } else {
                return {};
            }
            break;
        case render::ShaderRegisterClass::sampler:
            if (resource.binding == 0U) base_color_sampler = true;
            else if (resource.binding == 1U) shadow_sampler = true;
            else return {};
            break;
        case render::ShaderRegisterClass::unordered_access:
            return {};
        }
    }

    const bool any_shadow_texture = std::any_of(
        shadow_textures.begin(), shadow_textures.end(), [](const bool value) { return value; }
    );
    const bool all_shadow_textures = std::all_of(
        shadow_textures.begin(), shadow_textures.end(), [](const bool value) { return value; }
    );
    const bool legacy_shadow_set = shadow_textures[0] &&
        std::none_of(
            shadow_textures.begin() + 1,
            shadow_textures.end(),
            [](const bool value) { return value; }
        );
    const bool cascaded_shadow_set = all_shadow_textures;
    const bool directional_shadow_set_valid = !any_shadow_texture || legacy_shadow_set || cascaded_shadow_set;
    const bool any_point_shadow_texture = std::any_of(
        point_shadow_textures.begin(), point_shadow_textures.end(), [](const bool value) { return value; }
    );
    const bool all_point_shadow_textures = std::all_of(
        point_shadow_textures.begin(), point_shadow_textures.end(), [](const bool value) { return value; }
    );
    const bool point_shadow_set_valid = !any_point_shadow_texture || all_point_shadow_textures;
    const bool any_shadow_resource = any_shadow_texture || any_point_shadow_texture;
    const bool sampler_valid = shadow_sampler == any_shadow_resource;

    return FragmentResourceContract{
        .valid = material_constants && base_color_texture && base_color_sampler &&
            directional_shadow_set_valid && point_shadow_set_valid && sampler_valid,
        .directional_shadow_cascade_count = cascaded_shadow_set
            ? static_cast<std::uint32_t>(runtime_shadow_cascade_count)
            : legacy_shadow_set ? 1U : 0U,
        .shadow_texture_binding_base = 1U,
        .point_shadow_light_capacity = all_point_shadow_textures
            ? static_cast<std::uint32_t>(runtime_point_shadow_light_count) : 0U,
        .point_shadow_texture_binding_base = 5U,
    };
}

[[nodiscard]] FragmentResourceContract v3_fragment_resource_contract(
    const render::ShaderModule& module, const bool allow_forward_gi
) noexcept {
    bool material_constants = false;
    std::array<bool, 4U> material_textures{};
    bool material_sampler = false;
    std::array<bool, runtime_shadow_cascade_count> shadow_textures{};
    constexpr std::uint32_t point_shadow_base = 18U;
    std::array<bool, runtime_point_shadow_light_count * runtime_point_shadow_face_count> point_shadow_textures{};
    bool shadow_sampler = false;
    std::array<bool, 9U> environment_textures{};
    bool environment_sampler = false;
    for (const auto& resource : module.resources()) {
        if (resource.space != 0U || resource.count != 1U || resource.unbounded) return {};
        switch (resource.register_class) {
        case render::ShaderRegisterClass::constant_buffer:
            if (resource.binding != 0U && resource.binding != 1U) return {};
            if (resource.binding == 1U) material_constants = true;
            break;
        case render::ShaderRegisterClass::shader_resource:
            if (resource.binding <= 3U) {
                material_textures[resource.binding] = true;
            } else if (resource.binding >= 4U && resource.binding < 4U + runtime_shadow_cascade_count) {
                shadow_textures[resource.binding - 4U] = true;
            } else if (resource.binding >= 8U && resource.binding <= 16U) {
                environment_textures[resource.binding - 8U] = true;
            } else if (resource.binding == 17U) {
                // Optional direct-material ambient-occlusion visibility.
            } else if (allow_forward_gi && (resource.binding == 30U || resource.binding == 31U)) {
                // Paired opt-in V3 forward GI inputs; never inferred for other materials.
            } else if (resource.binding == 32U) {
                // Optional screen-space reflection radiance. Missing hits keep probes.
            } else if (resource.binding >= point_shadow_base &&
                       resource.binding - point_shadow_base < point_shadow_textures.size()) {
                point_shadow_textures[resource.binding - point_shadow_base] = true;
            } else {
                return {};
            }
            break;
        case render::ShaderRegisterClass::sampler:
            if (resource.binding == 0U) material_sampler = true;
            else if (resource.binding == 1U) shadow_sampler = true;
            else if (resource.binding == 2U) environment_sampler = true;
            else return {};
            break;
        case render::ShaderRegisterClass::unordered_access:
            return {};
        }
    }

    const bool all_material_textures = std::all_of(
        material_textures.begin(), material_textures.end(), [](const bool value) { return value; }
    );
    const bool any_shadow_texture = std::any_of(
        shadow_textures.begin(), shadow_textures.end(), [](const bool value) { return value; }
    );
    const bool all_shadow_textures = std::all_of(
        shadow_textures.begin(), shadow_textures.end(), [](const bool value) { return value; }
    );
    const bool legacy_shadow_set = shadow_textures[0] &&
        std::none_of(
            shadow_textures.begin() + 1, shadow_textures.end(), [](const bool value) { return value; }
        );
    const bool any_point_shadow_texture = std::any_of(
        point_shadow_textures.begin(), point_shadow_textures.end(), [](const bool value) { return value; }
    );
    const bool all_point_shadow_textures = std::all_of(
        point_shadow_textures.begin(), point_shadow_textures.end(), [](const bool value) { return value; }
    );
    const bool shadow_set_valid = (!any_shadow_texture || legacy_shadow_set || all_shadow_textures) &&
        (!any_point_shadow_texture || all_point_shadow_textures) &&
        shadow_sampler == (any_shadow_texture || any_point_shadow_texture);

    const auto environment = render::material_environment_bindings(environment_textures, environment_sampler);

    return FragmentResourceContract{
        .valid = material_constants && all_material_textures && material_sampler && shadow_set_valid &&
            environment.has_value(),
        .directional_shadow_cascade_count = all_shadow_textures
            ? static_cast<std::uint32_t>(runtime_shadow_cascade_count)
            : legacy_shadow_set ? 1U : 0U,
        .shadow_texture_binding_base = 4U,
        .point_shadow_light_capacity = all_point_shadow_textures
            ? static_cast<std::uint32_t>(runtime_point_shadow_light_count) : 0U,
        .point_shadow_texture_binding_base = point_shadow_base,
        .environment_source_count = environment ? environment->source_count : 0U,
        .environment_brdf_mask = environment ? environment->brdf_mask : 0U,
    };
}

[[nodiscard]] std::unique_ptr<render::Buffer> create_material_constants(
    render::Device& device,
    const render::RenderMaterialAsset& material
) {
    render::BufferDesc desc;
    desc.size = sizeof(MaterialConstants);
    desc.usage = render::BufferUsage::uniform;
    desc.memory = render::MemoryLocation::cpu_to_gpu;
    desc.debug_name = "VICE Runtime material constants";
    auto buffer = device.create_buffer(desc);
    if (!buffer) return nullptr;

    const MaterialConstants constants{
        .base_color = {
            material.base_color.red,
            material.base_color.green,
            material.base_color.blue,
            material.base_color.alpha,
        },
        .metallic = material.metallic,
        .roughness = material.roughness,
        .normal_scale = material.normal_scale,
        .emissive_intensity = material.emissive_intensity,
        .emissive_color = {
            material.emissive_color.red,
            material.emissive_color.green,
            material.emissive_color.blue,
            material.emissive_color.alpha,
        },
    };
    if (!buffer->write(0U, std::as_bytes(std::span{&constants, 1}))) return nullptr;
    return buffer;
}

[[nodiscard]] std::unique_ptr<render::Sampler> create_material_sampler(
    render::Device& device,
    const render::RenderMaterialAsset& material
) {
    render::SamplerDesc desc;
    desc.min_filter = material.min_filter;
    desc.mag_filter = material.mag_filter;
    desc.mip_filter = material.mip_filter;
    desc.address_u = material.address_u;
    desc.address_v = material.address_v;
    desc.address_w = material.address_w;
    desc.max_anisotropy = material.max_anisotropy;
    desc.debug_name = "VICE Runtime project material sampler";
    return device.create_sampler(desc);
}

void set_diagnostics(std::string* const diagnostics, std::string message) {
    if (diagnostics != nullptr) *diagnostics = std::move(message);
}

} // namespace

bool CookedRenderMaterialCatalog::load(const std::filesystem::path& content_root) {
    records_.clear();
    diagnostics_.clear();

    std::error_code error;
    if (content_root.empty() || !std::filesystem::is_directory(content_root, error)) {
        diagnostics_ = error
            ? "Could not inspect runtime content root: " + error.message()
            : "Runtime content root is not available.";
        return false;
    }

    std::unordered_set<world::ResourceId, world::ResourceIdHash> seen;
    std::filesystem::recursive_directory_iterator iterator{
        content_root,
        std::filesystem::directory_options::skip_permission_denied,
        error,
    };
    const std::filesystem::recursive_directory_iterator end;
    if (error) {
        diagnostics_ = "Could not enumerate runtime render materials: " + error.message();
        return false;
    }

    for (; iterator != end; iterator.increment(error)) {
        if (error) {
            diagnostics_ = "Could not enumerate runtime render materials: " + error.message();
            return false;
        }
        if (!iterator->is_regular_file() || iterator->path().extension() != ".vmatc") continue;

        auto loaded = render::load_render_material_asset(iterator->path());
        if (!loaded.asset.has_value()) {
            diagnostics_ = "Could not load cooked runtime render material `" +
                iterator->path().generic_string() + "`: " + loaded.diagnostics;
            return false;
        }
        const world::ResourceId resource{world::PersistentId{loaded.asset->stable_id}};
        if (!resource.valid()) {
            diagnostics_ = "Cooked runtime render material has no stable ID: " +
                iterator->path().generic_string();
            return false;
        }
        if (!seen.insert(resource).second) {
            diagnostics_ = "Duplicate cooked runtime render material stable ID `" +
                resource.value.to_string() + "`.";
            return false;
        }
        records_.push_back(CookedRenderMaterialRecord{
            .resource_id = resource,
            .path = iterator->path(),
            .asset = std::move(*loaded.asset),
        });
    }
    return true;
}

const CookedRenderMaterialRecord* CookedRenderMaterialCatalog::find(
    const world::ResourceId resource_id
) const noexcept {
    const auto found = std::find_if(records_.begin(), records_.end(), [resource_id](const auto& record) {
        return record.resource_id == resource_id;
    });
    return found == records_.end() ? nullptr : &*found;
}

std::span<const CookedRenderMaterialRecord> CookedRenderMaterialCatalog::records() const noexcept {
    return records_;
}

const std::string& CookedRenderMaterialCatalog::diagnostics() const noexcept {
    return diagnostics_;
}

namespace detail {

struct RuntimeMaterialLibrary::State {
    struct MaterialGpu {
        std::unique_ptr<render::ShaderModule> vertex_shader;
        std::unique_ptr<render::ShaderModule> fragment_shader;
        std::unique_ptr<render::GraphicsPipeline> pipeline, depth_pipeline, skin_guide_pipeline;
        std::unique_ptr<render::ShaderModule> skin_guide_fragment;
        bool skin_gi_bindings = false;
        std::unique_ptr<render::Buffer> constants;
        world::ResourceId base_color_texture{};
        world::ResourceId normal_texture{};
        world::ResourceId orm_texture{};
        world::ResourceId emissive_texture{};
        bool opaque_thin_foliage = false;
        std::unique_ptr<render::Sampler> sampler;
        std::uint32_t directional_shadow_cascade_count = 0;
        std::uint32_t shadow_texture_binding_base = 1U;
        std::uint32_t point_shadow_light_capacity = 0U;
        std::uint32_t point_shadow_texture_binding_base = 5U;
        std::uint32_t environment_source_count = 0U;
        std::uint32_t environment_brdf_mask = 0U;
        bool masked_directional_shadows = false;
        bool screen_space_reflection_binding = false;
        bool authored_tangent_stream = false;
    };

    std::shared_ptr<const RuntimeMaterialContentGeneration> content_generation;
    CookedRenderMaterialCatalog catalog;
    RuntimeTextureLibrary textures;
    std::unordered_map<world::ResourceId, MaterialGpu, world::ResourceIdHash> materials;
};

RuntimeMaterialLibrary::RuntimeMaterialLibrary() : state_{std::make_unique<State>()} {}
RuntimeMaterialLibrary::~RuntimeMaterialLibrary() = default;
RuntimeMaterialLibrary::RuntimeMaterialLibrary(RuntimeMaterialLibrary&&) noexcept = default;
RuntimeMaterialLibrary& RuntimeMaterialLibrary::operator=(RuntimeMaterialLibrary&&) noexcept = default;

bool RuntimeMaterialLibrary::initialize(
    render::Device& device,
    const render::TextureFormat color_format,
    const std::span<const render::VertexBufferLayoutDesc> vertex_layouts,
    const std::filesystem::path& content_root,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime material library state is unavailable.");
        return false;
    }
    state_->content_generation.reset();
    state_->materials.clear();
    if (!state_->catalog.load(content_root)) {
        set_diagnostics(diagnostics, state_->catalog.diagnostics());
        return false;
    }
    const bool has_leaf_material = std::ranges::any_of(state_->catalog.records(), [](const auto& record) {
        return render::render_material_uses_opaque_thin_foliage(record.asset.version);
    });
    if (!state_->textures.initialize(device, content_root, diagnostics, false, has_leaf_material)) return false;

    for (const auto& record : state_->catalog.records()) {
        const bool textured = record.asset.version >= render::render_material_asset_format_version_v2;
        const bool extended_pbr = record.asset.version >= render::render_material_asset_format_version_v3;
        const bool gpu_scene_pbr = render::render_material_uses_gpu_scene_pbr(record.asset.version);

        if (gpu_scene_pbr) {
            const world::ResourceId base_color_id{world::PersistentId{record.asset.base_color_texture}};
            const world::ResourceId normal_id{world::PersistentId{record.asset.normal_texture}};
            const world::ResourceId orm_id{world::PersistentId{record.asset.orm_texture}};
            const world::ResourceId emissive_id{world::PersistentId{record.asset.emissive_texture}};
            if (state_->textures.catalog().find(base_color_id) == nullptr ||
                state_->textures.catalog().find(normal_id) == nullptr ||
                state_->textures.catalog().find(orm_id) == nullptr ||
                state_->textures.catalog().find(emissive_id) == nullptr) {
                set_diagnostics(diagnostics, "Render material `" + record.resource_id.value.to_string() +
                    "` references one or more missing V4 GPU-scene PBR textures.");
                return false;
            }
            const bool leaf = render::render_material_uses_opaque_thin_foliage(record.asset.version);
            if (leaf && (state_->textures.catalog().find(orm_id)->asset.color_space != render::TextureColorSpace::linear ||
                         state_->textures.catalog().find(normal_id)->asset.color_space != render::TextureColorSpace::linear)) {
                set_diagnostics(diagnostics, "V6 opaque foliage requires linear optical ORM and normal textures.");
                return false;
            }
            state_->materials.emplace(record.resource_id, State::MaterialGpu{
                .base_color_texture = base_color_id,
                .normal_texture = normal_id,
                .orm_texture = orm_id,
                .emissive_texture = emissive_id,
                .opaque_thin_foliage = leaf,
            });
            continue;
        }

        const auto vertex_manifest = (
            record.path.parent_path() / record.asset.vertex_shader_manifest
        ).lexically_normal();
        const auto fragment_manifest = (
            record.path.parent_path() / record.asset.fragment_shader_manifest
        ).lexically_normal();
        auto vertex = render::load_cooked_shader(device, vertex_manifest);
        if (!vertex) {
            set_diagnostics(diagnostics, "Could not load vertex shader for render material `" +
                record.resource_id.value.to_string() + "`: " + vertex.diagnostics);
            return false;
        }
        auto fragment = render::load_cooked_shader(device, fragment_manifest);
        if (!fragment) {
            set_diagnostics(diagnostics, "Could not load fragment shader for render material `" +
                record.resource_id.value.to_string() + "`: " + fragment.diagnostics);
            return false;
        }

        const auto authored = render::authored_tangent::material_contract(
            record.asset.version, vertex.entry_point, fragment.entry_point);
        if (!authored.valid || (authored.enabled && vertex_layouts.size() != 1)) {
            set_diagnostics(diagnostics, "Authored tangent shader entries require a paired static direct PBR material.");
            return false;
        }
        std::uint32_t directional_shadow_cascade_count = 0;
        std::uint32_t shadow_texture_binding_base = 1U;
        std::uint32_t point_shadow_light_capacity = 0U;
        std::uint32_t point_shadow_texture_binding_base = 5U;
        std::uint32_t environment_source_count = 0U;
        std::uint32_t environment_brdf_mask = 0U;
        bool resources_valid = false;
        const bool v3 = record.asset.version == render::render_material_asset_format_version_v3;
        const bool opaque_bounce_entry = v3 && fragment.entry_point == "vice_opaque_bounce_fs";
        const bool forward_receiver_entry = v3 && (fragment.entry_point == "vice_skin_fs" || opaque_bounce_entry);
        const auto has_receiver_binding = [&](const std::uint32_t n) {
            return std::ranges::any_of(fragment.module->resources(), [n](const auto& r) {
                return r.register_class == render::ShaderRegisterClass::shader_resource && r.binding == n &&
                    r.space == 0U && r.count == 1U && !r.unbounded;
            });
        };
        const bool skin_gi_bindings = forward_receiver_entry && has_receiver_binding(30U) && has_receiver_binding(31U);
        const bool screen_space_reflection_binding = has_receiver_binding(32U);
        if (fragment.entry_point == "vice_opaque_bounce_fs" && (!skin_gi_bindings ||
            vertex.entry_point != "vice_surface_vs")) {
            set_diagnostics(diagnostics, "Opaque bounce requires the stock V3 forward vertex stream and paired t30/t31 receiver inputs.");
            return false;
        }
        if (extended_pbr) {
            const auto fragment_contract = v3_fragment_resource_contract(*fragment.module, skin_gi_bindings);
            resources_valid = valid_v2_vertex_resources(*vertex.module) && fragment_contract.valid;
            directional_shadow_cascade_count = fragment_contract.directional_shadow_cascade_count;
            shadow_texture_binding_base = fragment_contract.shadow_texture_binding_base;
            point_shadow_light_capacity = fragment_contract.point_shadow_light_capacity;
            point_shadow_texture_binding_base = fragment_contract.point_shadow_texture_binding_base;
            environment_source_count = fragment_contract.environment_source_count;
            environment_brdf_mask = fragment_contract.environment_brdf_mask;
        } else if (textured) {
            const auto fragment_contract = v2_fragment_resource_contract(*fragment.module);
            resources_valid = valid_v2_vertex_resources(*vertex.module) && fragment_contract.valid;
            directional_shadow_cascade_count = fragment_contract.directional_shadow_cascade_count;
            shadow_texture_binding_base = fragment_contract.shadow_texture_binding_base;
            point_shadow_light_capacity = fragment_contract.point_shadow_light_capacity;
            point_shadow_texture_binding_base = fragment_contract.point_shadow_texture_binding_base;
        } else {
            resources_valid = valid_v1_resources(*vertex.module, 0U) &&
                valid_v1_resources(*fragment.module, 1U);
        }
        if (vertex.module->stage() != render::ShaderStage::vertex ||
            fragment.module->stage() != render::ShaderStage::fragment || !resources_valid) {
            set_diagnostics(diagnostics, "Render material `" + record.resource_id.value.to_string() +
                "` does not satisfy its VICE shader binding contract.");
            return false;
        }

        world::ResourceId base_color_texture{};
        world::ResourceId normal_texture{};
        world::ResourceId orm_texture{};
        world::ResourceId emissive_texture{};
        std::unique_ptr<render::Sampler> sampler;
        if (textured) {
            const world::ResourceId texture_id{world::PersistentId{record.asset.base_color_texture}};
            base_color_texture = texture_id;
            if (state_->textures.catalog().find(texture_id) == nullptr) {
                set_diagnostics(diagnostics, "Render material `" + record.resource_id.value.to_string() +
                    "` references missing cooked texture `" + texture_id.value.to_string() + "`.");
                return false;
            }
            if (extended_pbr) {
                const world::ResourceId normal_id{world::PersistentId{record.asset.normal_texture}};
                const world::ResourceId orm_id{world::PersistentId{record.asset.orm_texture}};
                const world::ResourceId emissive_id{world::PersistentId{record.asset.emissive_texture}};
                normal_texture = normal_id;
                orm_texture = orm_id;
                emissive_texture = emissive_id;
                if (state_->textures.catalog().find(normal_id) == nullptr ||
                    state_->textures.catalog().find(orm_id) == nullptr ||
                    state_->textures.catalog().find(emissive_id) == nullptr) {
                    set_diagnostics(diagnostics, "Render material `" + record.resource_id.value.to_string() +
                        "` references one or more missing V3 PBR textures.");
                    return false;
                }
            }
            sampler = create_material_sampler(device, record.asset);
            if (!sampler) {
                set_diagnostics(diagnostics, "Could not create sampler for render material `" +
                    record.resource_id.value.to_string() + "`.");
                return false;
            }
        }

        render::GraphicsPipelineDesc pipeline_desc;
        pipeline_desc.vertex_shader = vertex.module.get();
        pipeline_desc.fragment_shader = fragment.module.get();
        pipeline_desc.color_format = color_format;
        pipeline_desc.cull_mode = render::CullMode::none;
        pipeline_desc.depth.format = render::TextureFormat::depth32_float;
        pipeline_desc.depth.test_enabled = true;
        const bool blended = render::render_material_uses_alpha_blending(record.asset.version);
        const bool colored_transmission = (fragment.entry_point == "vice_colored_architectural_glass_fs" ||
            fragment.entry_point == "vice_imported_thin_glass_fs" || authored.colored_transmission);
        if (colored_transmission && !blended) {
            set_diagnostics(diagnostics, "Colored transmission requires the V5 blended material path.");
            return false;
        }
        pipeline_desc.blend = colored_transmission ? render::BlendMode::colored_transmission :
            blended ? render::BlendMode::alpha : render::BlendMode::opaque;
        // HDR alpha accumulates the coverage of surfaces composited without motion.
        pipeline_desc.write_alpha = blended;
        pipeline_desc.depth.write_enabled = !blended;
        pipeline_desc.depth.compare = render::CompareOp::less_equal;
        std::array<render::VertexBufferLayoutDesc, 2> authored_layouts{};
        if (authored.enabled) {
            authored_layouts = {vertex_layouts.front(), render::authored_tangent::tangent_layout};
            if (!render::is_valid(std::span<const render::VertexBufferLayoutDesc>{authored_layouts})) {
                set_diagnostics(diagnostics, "Authored tangent vertex stream layout is invalid.");
                return false;
            }
            pipeline_desc.vertex_buffers = authored_layouts;
        } else pipeline_desc.vertex_buffers = vertex_layouts;
        pipeline_desc.debug_name = "VICE Runtime project material pipeline";
        auto pipeline = device.create_graphics_pipeline(pipeline_desc);
        if (!pipeline) {
            set_diagnostics(diagnostics, "Renderer rejected pipeline for render material `" +
                record.resource_id.value.to_string() + "`.");
            return false;
        }
        std::unique_ptr<render::GraphicsPipeline> depth_pipeline;
        if (!blended) {
            // Match the color vertex program exactly in the depth prepass.
            auto depth_desc = pipeline_desc;
            depth_desc.fragment_shader = nullptr;
            depth_desc.color_format = render::TextureFormat::undefined;
            depth_desc.debug_name = "VICE Runtime project material camera depth pipeline";
            depth_pipeline = device.create_graphics_pipeline(depth_desc);
            if (!depth_pipeline) {
                set_diagnostics(diagnostics, "Could not create material camera depth pipeline.");
                return false;
            }
        }
        std::unique_ptr<render::GraphicsPipeline> skin_guide_pipeline;
        std::unique_ptr<render::ShaderModule> skin_guide_fragment;
#if defined(VICE_RUNTIME_SKIN_RECEIVER_GUIDE_MANIFEST)
        const auto skin_guide_manifest = builtin_shader_manifest(VICE_RUNTIME_SKIN_RECEIVER_GUIDE_MANIFEST);
        std::error_code skin_manifest_error;
        if (skin_gi_bindings && device.capabilities().ray_tracing &&
            std::filesystem::is_regular_file(skin_guide_manifest, skin_manifest_error)) {
            auto guide = render::load_cooked_shader(device, skin_guide_manifest);
            if (!guide || guide.module->stage() != render::ShaderStage::fragment) {
                set_diagnostics(diagnostics, "Could not load the V3 skin guide fragment."); return false;
            }
            auto guide_desc = pipeline_desc;
            guide_desc.color_format = render::TextureFormat::rgba16_float;
            guide_desc.fragment_shader = guide.module.get();
            guide_desc.depth.write_enabled = false;
            guide_desc.depth.compare = render::CompareOp::equal;
            guide_desc.write_alpha = true;
            guide_desc.debug_name = "VICE V3 skin receiver normal guide";
            skin_guide_pipeline = device.create_graphics_pipeline(guide_desc);
            if (!skin_guide_pipeline) {
                set_diagnostics(diagnostics, "Could not create the V3 skin normal guide pipeline."); return false;
            }
            skin_guide_fragment = std::move(guide.module);
        }
#endif
        auto constants = create_material_constants(device, record.asset);
        if (!constants) {
            set_diagnostics(diagnostics, "Could not create constants for render material `" +
                record.resource_id.value.to_string() + "`.");
            return false;
        }

        state_->materials.emplace(record.resource_id, State::MaterialGpu{
            .vertex_shader = std::move(vertex.module),
            .fragment_shader = std::move(fragment.module),
            .pipeline = std::move(pipeline),
            .depth_pipeline = std::move(depth_pipeline),
            .skin_guide_pipeline = std::move(skin_guide_pipeline),
            .skin_guide_fragment = std::move(skin_guide_fragment),
            .skin_gi_bindings = skin_gi_bindings,
            .constants = std::move(constants),
            .base_color_texture = base_color_texture,
            .normal_texture = normal_texture,
            .orm_texture = orm_texture,
            .emissive_texture = emissive_texture,
            .sampler = std::move(sampler),
            .directional_shadow_cascade_count = directional_shadow_cascade_count,
            .shadow_texture_binding_base = shadow_texture_binding_base,
            .point_shadow_light_capacity = point_shadow_light_capacity,
            .point_shadow_texture_binding_base = point_shadow_texture_binding_base,
            .environment_source_count = environment_source_count,
            .environment_brdf_mask = environment_brdf_mask,
            .screen_space_reflection_binding = screen_space_reflection_binding,
            .masked_directional_shadows = blended &&
                (fragment.entry_point == "vice_masked_foliage_fs" ||
                 fragment.entry_point == "vice_masked_hair_card_fs"),
            .authored_tangent_stream = authored.enabled,
        });
    }

    state_->content_generation = std::make_shared<const RuntimeMaterialContentGeneration>(
        RuntimeMaterialContentGeneration{.device = &device}
    );
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

RuntimeMaterialBinding RuntimeMaterialLibrary::find(
    const world::ResourceId resource_id
) const noexcept {
    if (state_ == nullptr) return {};
    const auto found = state_->materials.find(resource_id);
    if (found == state_->materials.end()) return {};
    const auto resolve = [&](const world::ResourceId texture, const RuntimeMaterialTextureChannel channel) {
        return texture.valid() ? state_->textures.resolve(texture, channel) : nullptr;
    };
    return RuntimeMaterialBinding{
        .pipeline = found->second.pipeline.get(),
        .depth_pipeline = found->second.depth_pipeline.get(),
        .skin_guide_pipeline = found->second.skin_guide_pipeline.get(),
        .skin_gi_bindings = found->second.skin_gi_bindings,
        .constants = found->second.constants.get(),
        .base_color_texture = resolve(found->second.base_color_texture, RuntimeMaterialTextureChannel::base_color),
        .normal_texture = resolve(found->second.normal_texture, RuntimeMaterialTextureChannel::normal),
        .orm_texture = resolve(found->second.orm_texture, found->second.opaque_thin_foliage
            ? RuntimeMaterialTextureChannel::optical_orm : RuntimeMaterialTextureChannel::orm),
        .emissive_texture = resolve(found->second.emissive_texture, RuntimeMaterialTextureChannel::emissive),
        .sampler = found->second.sampler.get(),
        .constants_size = found->second.constants != nullptr ? sizeof(MaterialConstants) : 0U,
        .directional_shadow_cascade_count = found->second.directional_shadow_cascade_count,
        .shadow_texture_binding_base = found->second.shadow_texture_binding_base,
        .point_shadow_light_capacity = found->second.point_shadow_light_capacity,
        .point_shadow_texture_binding_base = found->second.point_shadow_texture_binding_base,
        .environment_source_count = found->second.environment_source_count,
        .environment_brdf_mask = found->second.environment_brdf_mask,
        .screen_space_reflection_binding = found->second.screen_space_reflection_binding,
        .authored_tangent_stream = found->second.authored_tangent_stream,
    };
}

bool RuntimeMaterialLibrary::casts_masked_directional_shadows(
    const world::ResourceId id
) const noexcept {
    if (state_ == nullptr) return false;
    const auto found = state_->materials.find(id);
    return found != state_->materials.end() && found->second.masked_directional_shadows;
}

bool RuntimeMaterialLibrary::set_texture_residency(
    const std::span<const world::ResourceId> resources,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime material library state is unavailable.");
        return false;
    }
    return state_->textures.set_residency(resources, diagnostics);
}

bool RuntimeMaterialLibrary::set_texture_mip_residency(
    const std::span<const RuntimeTextureResidencyRequest> resources,
    std::string* const diagnostics
) {
    if (state_ == nullptr) {
        set_diagnostics(diagnostics, "Runtime material library state is unavailable.");
        return false;
    }
    return state_->textures.set_mip_residency(resources, diagnostics);
}

render::Texture* RuntimeMaterialLibrary::resolve_texture(
    const world::ResourceId resource_id,
    const RuntimeMaterialTextureChannel channel
) const noexcept {
    return state_ != nullptr ? state_->textures.resolve(resource_id, channel) : nullptr;
}

const CookedRenderMaterialCatalog& RuntimeMaterialLibrary::catalog() const noexcept {
    return state_->catalog;
}

const CookedTextureCatalog& RuntimeMaterialLibrary::texture_catalog() const noexcept {
    return state_->textures.catalog();
}

std::shared_ptr<const RuntimeMaterialContentGeneration>
RuntimeMaterialLibrary::content_generation() const noexcept {
    return state_ != nullptr ? state_->content_generation : nullptr;
}

std::uint64_t RuntimeMaterialLibrary::texture_residency_generation() const noexcept {
    return state_ != nullptr ? state_->textures.residency_generation() : 0U;
}

std::uint64_t RuntimeMaterialLibrary::resident_texture_bytes() const noexcept {
    return state_ != nullptr ? state_->textures.resident_bytes() : 0U;
}

} // namespace detail
} // namespace vice::runtime
