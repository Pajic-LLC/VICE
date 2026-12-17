#include <vice/render/ray_tracing.hpp>
#include <vice/render/shader_asset.hpp>
#include <vice/runtime/ray_diffuse_gi.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition << '\n'; \
        return __LINE__; \
    } \
} while (false)

namespace {

[[nodiscard]] vice::render::ShaderBindingKey binding(
    const vice::render::ShaderRegisterClass register_class,
    const std::uint32_t slot
) noexcept {
    return vice::render::ShaderBindingKey{
        .register_class = register_class,
        .binding = slot,
        .space = 0U,
        .array_element = 0U,
    };
}

[[nodiscard]] bool near(
    const float left,
    const float right,
    const float epsilon = 0.03F
) noexcept {
    return std::isfinite(left) && std::isfinite(right) && std::abs(left - right) <= epsilon;
}

[[nodiscard]] vice::math::Vec3 scaled(
    const vice::math::Vec3 value,
    const float scale
) noexcept {
    return {value.x * scale, value.y * scale, value.z * scale};
}

[[nodiscard]] vice::math::Vec3 added(
    const vice::math::Vec3 left,
    const vice::math::Vec3 right
) noexcept {
    return {left.x + right.x, left.y + right.y, left.z + right.z};
}

[[nodiscard]] vice::math::Vec3 subtracted(
    const vice::math::Vec3 left,
    const vice::math::Vec3 right
) noexcept {
    return {left.x - right.x, left.y - right.y, left.z - right.z};
}

} // namespace

int main([[maybe_unused]] const int argc, [[maybe_unused]] char** argv) {
#if !defined(VICE_RUNTIME_RAY_DIFFUSE_GI_MANIFEST) || \
    !defined(VICE_RUNTIME_RAY_REFLECTION_VALIDATION_READBACK_MANIFEST)
    return 0;
#else
    using namespace vice;
    using namespace vice::render;
    using namespace vice::runtime;
    bool reuse = false;
    const char* manifest_path = VICE_RUNTIME_RAY_DIFFUSE_GI_MANIFEST;
#ifdef VICE_RUNTIME_WORLD_RAY_REUSE_MANIFEST
    reuse = argc >= 2 && std::string_view{argv[1]} == "--reuse";
    if (reuse) manifest_path = VICE_RUNTIME_WORLD_RAY_REUSE_MANIFEST;
#endif
    const bool expect_hit = !reuse && (argc < 2 || std::string_view{argv[1]} != "--miss");

    std::ifstream input{manifest_path, std::ios::binary};
    CHECK(input.good());
    const std::string json{
        std::istreambuf_iterator<char>{input},
        std::istreambuf_iterator<char>{}
    };
    const CookedShaderManifest manifest = parse_cooked_shader_manifest(json);
    CHECK(manifest.valid);
    CHECK(manifest.stage == ShaderStage::compute);
    CHECK(manifest.entry_point == (reuse ? "vice_world_ray_reuse_cs" : "vice_ray_diffuse_gi_interleaved_cs"));
    CHECK(manifest.compute_thread_group_size.has_value());
    CHECK(manifest.compute_thread_group_size->x > 0U);
    CHECK(manifest.compute_thread_group_size->y > 0U);
    CHECK(manifest.compute_thread_group_size->z == 1U);

    const auto tlas_resource = std::find_if(
        manifest.resources.begin(),
        manifest.resources.end(),
        [](const ShaderResourceBindingDesc& resource) {
            return resource.register_class == ShaderRegisterClass::shader_resource &&
                resource.binding == 0U && resource.space == 0U;
        }
    );
    CHECK(tlas_resource != manifest.resources.end());
    CHECK(tlas_resource->kind == ShaderResourceKind::acceleration_structure);

    const auto scene_index_resource = std::find_if(
        manifest.resources.begin(),
        manifest.resources.end(),
        [](const ShaderResourceBindingDesc& resource) {
            return resource.register_class == ShaderRegisterClass::shader_resource &&
                resource.binding == 4U && resource.space == 0U;
        }
    );
    CHECK(scene_index_resource != manifest.resources.end());
    CHECK(scene_index_resource->kind == ShaderResourceKind::generic);

    auto device = Device::create();
    CHECK(device != nullptr);
    if (!device->capabilities().ray_tracing) {
        std::cout << "SKIP: " << backend_name(device->backend())
                  << " device exposes no hardware ray tracing; production diffuse-GI manifest validated.\n";
        return 0;
    }

    auto cooked_shader = load_cooked_shader(*device, manifest_path);
    CHECK(cooked_shader);
    CHECK(cooked_shader.compute_thread_group_size.has_value());
    auto pipeline = device->create_compute_pipeline(ComputePipelineDesc{
        .compute_shader = cooked_shader.module.get(),
        .thread_group_size = *cooked_shader.compute_thread_group_size,
        .debug_name = "production diffuse GI backend validation",
    });
    CHECK(pipeline != nullptr);

    auto readback_shader = load_cooked_shader(
        *device,
        VICE_RUNTIME_RAY_REFLECTION_VALIDATION_READBACK_MANIFEST
    );
    CHECK(readback_shader);
    CHECK(readback_shader.compute_thread_group_size.has_value());
    auto readback_pipeline = device->create_compute_pipeline(ComputePipelineDesc{
        .compute_shader = readback_shader.module.get(),
        .thread_group_size = *readback_shader.compute_thread_group_size,
        .debug_name = "diffuse GI radiance validation readback",
    });
    CHECK(readback_pipeline != nullptr);

    constexpr float near_plane = 0.1F;
    constexpr float far_plane = 10.0F;
    constexpr float surface_bias = 0.01F;
    constexpr float target_distance = 2.0F;
    constexpr std::uint32_t frame_index = 0U;
    constexpr math::Vec3 normal{0.0F, 0.0F, 1.0F};
    constexpr math::Vec3 surface_position{0.0F, 0.0F, -1.0F};

    const auto sample_direction = runtime_ray_diffuse_gi_direction(
        normal,
        0U,
        0U,
        frame_index
    );
    CHECK(sample_direction.has_value());
    CHECK(math::dot(*sample_direction, normal) > 0.0F);

    const math::Vec3 helper = std::abs(sample_direction->z) < 0.999F
        ? math::Vec3{0.0F, 0.0F, 1.0F}
        : math::Vec3{0.0F, 1.0F, 0.0F};
    const math::Vec3 tangent = math::normalize(math::cross(helper, *sample_direction));
    const math::Vec3 bitangent = math::cross(*sample_direction, tangent);
    const math::Vec3 ray_origin = added(surface_position, scaled(normal, surface_bias));
    const math::Vec3 target_center = added(ray_origin, scaled(*sample_direction, target_distance));
    const math::Vec3 vertex0 = added(added(target_center, scaled(tangent, 2.0F)), scaled(bitangent, 2.0F));
    const math::Vec3 vertex1 = added(subtracted(target_center, scaled(tangent, 2.0F)), scaled(bitangent, 2.0F));
    const math::Vec3 vertex2 = subtracted(target_center, scaled(bitangent, 2.0F));

    const std::array<float, 9> triangle_vertices{
        vertex0.x, vertex0.y, vertex0.z,
        vertex1.x, vertex1.y, vertex1.z,
        vertex2.x, vertex2.y, vertex2.z,
    };
    constexpr std::array<std::uint32_t, 3> triangle_indices{0U, 1U, 2U};
    constexpr std::uint64_t vertex_bytes = sizeof(triangle_vertices);
    constexpr std::uint64_t index_bytes = sizeof(triangle_indices);

    auto vertex_upload = device->create_buffer(BufferDesc{
        .size = vertex_bytes,
        .usage = BufferUsage::copy_source,
        .memory = MemoryLocation::cpu_to_gpu,
        .debug_name = "diffuse GI validation vertex upload",
    });
    auto index_upload = device->create_buffer(BufferDesc{
        .size = index_bytes,
        .usage = BufferUsage::copy_source,
        .memory = MemoryLocation::cpu_to_gpu,
        .debug_name = "diffuse GI validation index upload",
    });
    auto vertices = device->create_buffer(BufferDesc{
        .size = vertex_bytes,
        .usage = BufferUsage::vertex | BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "diffuse GI validation vertices",
    });
    auto indices = device->create_buffer(BufferDesc{
        .size = index_bytes,
        .usage = BufferUsage::index | BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "diffuse GI validation indices",
    });
    CHECK(vertex_upload != nullptr);
    CHECK(index_upload != nullptr);
    CHECK(vertices != nullptr);
    CHECK(indices != nullptr);
    CHECK(vertex_upload->write(0U, std::as_bytes(std::span{triangle_vertices})));
    CHECK(index_upload->write(0U, std::as_bytes(std::span{triangle_indices})));

    const AccelerationStructureTriangleGeometryDesc geometry{
        .vertex_buffer = vertices.get(),
        .vertex_offset = 0U,
        .vertex_count = 3U,
        .vertex_stride = 3U * sizeof(float),
        .vertex_format = VertexFormat::float32x3,
        .index_buffer = indices.get(),
        .index_offset = 0U,
        .index_count = 3U,
        .index_format = IndexFormat::uint32,
        .opaque = true,
    };
    const std::array geometries{geometry};
    const AccelerationStructureBuildDesc blas_desc{
        .type = AccelerationStructureType::bottom_level,
        .flags = AccelerationStructureBuildFlags::prefer_fast_trace,
        .geometries = geometries,
        .instances = {},
    };
    AccelerationStructureBuildSizes blas_sizes{};
    CHECK(query_acceleration_structure_build_sizes(*device, blas_desc, blas_sizes));
    auto blas = create_acceleration_structure(*device, blas_desc, blas_sizes);
    CHECK(blas != nullptr);

    const AccelerationStructureInstanceDesc instance{
        .bottom_level = blas.get(),
        .transform = {
            1.0F, 0.0F, 0.0F, 0.0F,
            0.0F, 1.0F, 0.0F, 0.0F,
            0.0F, 0.0F, 1.0F, 0.0F,
        },
        .instance_id = 17U,
        .mask = 0xFFU,
    };
    const std::array instances{instance};
    const AccelerationStructureBuildDesc tlas_desc{
        .type = AccelerationStructureType::top_level,
        .flags = AccelerationStructureBuildFlags::prefer_fast_trace,
        .geometries = {},
        .instances = instances,
    };
    AccelerationStructureBuildSizes tlas_sizes{};
    CHECK(query_acceleration_structure_build_sizes(*device, tlas_desc, tlas_sizes));
    auto tlas = create_acceleration_structure(*device, tlas_desc, tlas_sizes);
    CHECK(tlas != nullptr);

    constexpr std::uint32_t authoritative_scene_index = 42U;
    auto scene_index_upload = device->create_buffer(BufferDesc{
        .size = sizeof(authoritative_scene_index),
        .usage = BufferUsage::copy_source,
        .memory = MemoryLocation::cpu_to_gpu,
        .debug_name = "diffuse GI validation scene-index upload",
    });
    auto scene_indices = device->create_buffer(BufferDesc{
        .size = sizeof(authoritative_scene_index),
        .usage = BufferUsage::storage | BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "diffuse GI validation scene indices",
    });
    CHECK(scene_index_upload != nullptr);
    CHECK(scene_indices != nullptr);
    CHECK(scene_index_upload->write(
        0U,
        std::as_bytes(std::span{&authoritative_scene_index, 1U})
    ));

    auto camera_depth = device->create_texture(TextureDesc{
        .width = 1U,
        .height = 1U,
        .format = TextureFormat::depth32_float,
        .usage = TextureUsage::depth_attachment | TextureUsage::sampled,
        .debug_name = "diffuse GI validation depth",
    });
    auto surface_guide = device->create_texture(TextureDesc{
        .width = 1U,
        .height = 1U,
        .format = TextureFormat::rgba16_float,
        .usage = TextureUsage::sampled | TextureUsage::copy_destination,
        .debug_name = "diffuse GI validation surface guide",
    });
    auto environment = device->create_texture(TextureDesc{
        .width = 1U,
        .height = 1U,
        .format = TextureFormat::rgba16_float,
        .usage = TextureUsage::sampled | TextureUsage::copy_destination,
        .debug_name = "diffuse GI validation environment",
    });
    auto radiance = device->create_texture(TextureDesc{
        .width = 1U,
        .height = 1U,
        .format = TextureFormat::rgba16_float,
        .usage = TextureUsage::sampled | TextureUsage::storage,
        .debug_name = "diffuse GI validation radiance",
    });
    auto sampler = device->create_sampler(SamplerDesc{
        .debug_name = "diffuse GI validation sampler",
    });
    CHECK(camera_depth != nullptr);
    CHECK(surface_guide != nullptr);
    CHECK(environment != nullptr);
    CHECK(radiance != nullptr);
    CHECK(sampler != nullptr);

    constexpr std::array<std::uint16_t, 4> guide_pixel{
        0x3800U, 0x3800U, 0x0000U, 0x3C00U
    };
    constexpr std::array<std::uint16_t, 4> environment_pixel{
        0x3400U, 0x3800U, 0x3C00U, 0x3C00U
    };
    CHECK(surface_guide->write_2d(
        std::as_bytes(std::span{guide_pixel}),
        sizeof(guide_pixel)
    ));
    CHECK(environment->write_2d(
        std::as_bytes(std::span{environment_pixel}),
        sizeof(environment_pixel)
    ));

    constexpr float depth = 9.0F / 9.9F;
    auto depth_commands = device->create_command_list();
    CHECK(depth_commands != nullptr);
    CHECK(depth_commands->begin_depth_render_pass(*camera_depth, depth, true));
    CHECK(depth_commands->end_render_pass());
    const SubmissionId depth_submission = device->submit(std::move(depth_commands));
    CHECK(depth_submission != invalid_submission);
    CHECK(device->wait_for_submission(depth_submission));

    const RuntimeRayDiffuseGiCamera camera{
        .position = {},
        .forward = {0.0F, 0.0F, -1.0F},
        .up = {0.0F, 1.0F, 0.0F},
        .vertical_fov_radians = 1.0F,
        .aspect_ratio = 1.0F,
        .near_plane = near_plane,
        .far_plane = far_plane,
    };
    const auto constants = make_runtime_ray_diffuse_gi_constants(
        camera,
        1U,
        1U,
        0.5F,
        0.0F,
        frame_index,
        expect_hit ? 9.0F : target_distance * 0.5F,
        surface_bias
    );
    CHECK(constants.has_value());

    auto constant_buffer = device->create_buffer(BufferDesc{
        .size = sizeof(RuntimeRayDiffuseGiConstants),
        .usage = BufferUsage::uniform,
        .memory = MemoryLocation::cpu_to_gpu,
        .debug_name = "diffuse GI validation constants",
    });
    auto hits = device->create_buffer(BufferDesc{
        .size = sizeof(RuntimeRayDiffuseGiHit),
        .usage = BufferUsage::storage | BufferUsage::copy_source,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "diffuse GI validation hits",
    });
    auto hit_readback = device->create_buffer(BufferDesc{
        .size = sizeof(RuntimeRayDiffuseGiHit),
        .usage = BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_to_cpu,
        .debug_name = "diffuse GI validation hit readback",
    });
    auto radiance_probe = device->create_buffer(BufferDesc{
        .size = 4U * sizeof(float),
        .usage = BufferUsage::storage | BufferUsage::copy_source,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "diffuse GI validation radiance probe",
    });
    auto radiance_readback = device->create_buffer(BufferDesc{
        .size = 4U * sizeof(float),
        .usage = BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_to_cpu,
        .debug_name = "diffuse GI validation radiance readback",
    });
    CHECK(constant_buffer != nullptr);
    CHECK(hits != nullptr);
    CHECK(hit_readback != nullptr);
    CHECK(radiance_probe != nullptr);
    CHECK(radiance_readback != nullptr);
    CHECK(constant_buffer->write(
        0U,
        std::as_bytes(std::span{&*constants, 1U})
    ));

    auto commands = device->create_command_list();
    CHECK(commands != nullptr);
    CHECK(commands->copy_buffer(*vertex_upload, 0U, *vertices, 0U, vertex_bytes));
    CHECK(commands->copy_buffer(*index_upload, 0U, *indices, 0U, index_bytes));
    CHECK(commands->copy_buffer(
        *scene_index_upload,
        0U,
        *scene_indices,
        0U,
        sizeof(authoritative_scene_index)
    ));
    CHECK(build_acceleration_structure(*commands, *blas, blas_desc));
    CHECK(build_acceleration_structure(*commands, *tlas, tlas_desc));
    // A settled frame queries acceleration structures built by an earlier submission.
    const auto build_submission = device->submit(std::move(commands));
    CHECK(build_submission != invalid_submission);
    CHECK(device->wait_for_submission(build_submission));
    // One-pixel static sky: reusing an exact miss must preserve raw radiance,
    // count no ray, and never seed another frame. Invalidation restores traversal.
    constexpr std::uint32_t cache_stride = 32U;
    constexpr std::uint32_t cache_size = 2U * 131072U * cache_stride;
    constexpr std::uint32_t counts_size = 2U * sizeof(std::uint32_t);
    std::unique_ptr<Buffer> reuse_cb, reuse_cache, reuse_counts, reuse_readback;
    if (reuse) {
        reuse_cb = device->create_buffer(BufferDesc{
            .size = 4U * sizeof(std::uint32_t),
            .usage = BufferUsage::uniform, .memory = MemoryLocation::cpu_to_gpu,
        });
        reuse_cache = device->create_buffer(BufferDesc{
            .size = cache_size, .usage = BufferUsage::storage, .memory = MemoryLocation::gpu_only,
        });
        reuse_counts = device->create_buffer(BufferDesc{
            .size = counts_size, .usage = BufferUsage::storage | BufferUsage::copy_source,
            .memory = MemoryLocation::gpu_only,
        });
        reuse_readback = device->create_buffer(BufferDesc{
            .size = counts_size, .usage = BufferUsage::copy_destination, .memory = MemoryLocation::gpu_to_cpu,
        });
        CHECK(reuse_cb && reuse_cache && reuse_counts && reuse_readback);
    }

    std::array<float, 4U> first_radiance{};
    for (std::uint32_t test_epoch = 1U; test_epoch <= (reuse ? 8U : 1U); ++test_epoch) {
        const bool hit_expected = expect_hit || (reuse && test_epoch >= 7U);
        if (reuse) {
            auto frame = *constants;
            // Same sample sequence in every fixture frame. Frame five also falls in
            // the half of the pixel schedule eligible to skip a validated miss.
            frame.trace_parameters[2] = 5.0F;
            frame.trace_parameters[0] = hit_expected ? 9.0F : target_distance * 0.5F;
            CHECK(constant_buffer->write(0U, std::as_bytes(std::span{&frame, 1U})));
        }
        commands = device->create_command_list();
        CHECK(commands != nullptr);
        CHECK(commands->set_compute_pipeline(*pipeline));
        if (reuse) {
            const std::uint32_t flags = test_epoch == 5U ? 1U : (test_epoch == 7U ? 2U : 0U);
            const std::array controls{test_epoch, flags, 1U, 1U};
            CHECK(reuse_cb->write(0U, std::as_bytes(std::span{controls})));
            CHECK(commands->set_compute_constant_buffer(
                binding(ShaderRegisterClass::constant_buffer, 1U), *reuse_cb, 0U, sizeof(controls)));
            CHECK(commands->set_compute_storage_buffer(binding(ShaderRegisterClass::unordered_access, 2U),
                *reuse_cache, {.offset = 0U, .size = cache_size, .structure_stride = cache_stride}));
            CHECK(commands->set_compute_storage_buffer(binding(ShaderRegisterClass::unordered_access, 3U),
                *reuse_counts, {.offset = 0U, .size = counts_size, .structure_stride = counts_size}));
        }
        CHECK(commands->set_compute_constant_buffer(
            binding(ShaderRegisterClass::constant_buffer, 0U),
            *constant_buffer,
            0U,
            sizeof(RuntimeRayDiffuseGiConstants)
        ));
        CHECK(commands->set_compute_acceleration_structure(
            binding(ShaderRegisterClass::shader_resource, 0U),
            *tlas
        ));
        CHECK(commands->set_compute_texture(
            binding(ShaderRegisterClass::shader_resource, 1U),
            *camera_depth
        ));
        CHECK(commands->set_compute_texture(
            binding(ShaderRegisterClass::shader_resource, 2U),
            *surface_guide
        ));
        CHECK(commands->set_compute_texture(
            binding(ShaderRegisterClass::shader_resource, 3U),
            *environment
        ));
        CHECK(commands->set_compute_buffer(
            binding(ShaderRegisterClass::shader_resource, 4U),
            *scene_indices,
            BufferViewDesc{
                .offset = 0U,
                .size = sizeof(authoritative_scene_index),
                .structure_stride = sizeof(std::uint32_t),
            }
        ));
        CHECK(commands->set_compute_sampler(
            binding(ShaderRegisterClass::sampler, 0U),
            *sampler
        ));
        CHECK(commands->set_compute_storage_texture(
            binding(ShaderRegisterClass::unordered_access, 0U),
            *radiance
        ));
        CHECK(commands->set_compute_storage_buffer(
            binding(ShaderRegisterClass::unordered_access, 1U),
            *hits,
            BufferViewDesc{
                .offset = 0U,
                .size = sizeof(RuntimeRayDiffuseGiHit),
                .structure_stride = sizeof(RuntimeRayDiffuseGiHit),
            }
        ));
        CHECK(commands->dispatch(ComputeDispatchDesc{
            .group_count_x = 1U,
            .group_count_y = 1U,
            .group_count_z = 1U,
        }));

        CHECK(commands->set_compute_pipeline(*readback_pipeline));
        CHECK(commands->set_compute_texture(
            binding(ShaderRegisterClass::shader_resource, 0U),
            *radiance
        ));
        CHECK(commands->set_compute_storage_buffer(
            binding(ShaderRegisterClass::unordered_access, 0U),
            *radiance_probe,
            BufferViewDesc{
                .offset = 0U,
                .size = 4U * sizeof(float),
                .structure_stride = 4U * sizeof(float),
            }
        ));
        CHECK(commands->dispatch(ComputeDispatchDesc{
            .group_count_x = 1U,
            .group_count_y = 1U,
            .group_count_z = 1U,
        }));
        CHECK(commands->copy_buffer(
            *hits,
            0U,
            *hit_readback,
            0U,
            sizeof(RuntimeRayDiffuseGiHit)
        ));
        CHECK(commands->copy_buffer(
            *radiance_probe,
            0U,
            *radiance_readback,
            0U,
            4U * sizeof(float)
        ));

        if (reuse) CHECK(commands->copy_buffer(*reuse_counts, 0U, *reuse_readback, 0U, counts_size));
        const SubmissionId submission = device->submit(std::move(commands));
        CHECK(submission != invalid_submission);
        CHECK(device->wait_for_submission(submission));

        RuntimeRayDiffuseGiHit hit{};
        CHECK(hit_readback->read(
            0U,
            std::as_writable_bytes(std::span{&hit, 1U})
        ));
        CHECK(hit.instance_id_plus_one == (hit_expected ? authoritative_scene_index + 1U : 0U));
        if (hit_expected) {
            const math::Vec3 committed_position{
                hit.world_position[0], hit.world_position[1], hit.world_position[2]
            };
            const math::Vec3 center_delta = subtracted(committed_position, target_center);
            CHECK(std::sqrt(math::dot(center_delta, center_delta)) < 0.1F);
        }

        std::array<float, 4> diffuse_radiance{};
        CHECK(radiance_readback->read(
            0U,
            std::as_writable_bytes(std::span{diffuse_radiance})
        ));
        for (std::size_t channel = 0U; channel < 3U; ++channel) {
            CHECK(std::isfinite(diffuse_radiance[channel]));
            CHECK(diffuse_radiance[channel] >= 0.0F);
        }
        const std::array expected_sky = hit_expected ? std::array{0.0F, 0.0F, 0.0F}
                                                  : std::array{0.125F, 0.25F, 0.5F};
        for (std::size_t channel = 0U; channel < expected_sky.size(); ++channel) {
            CHECK(near(diffuse_radiance[channel], expected_sky[channel]));
        }
        CHECK(near(diffuse_radiance[3], hit_expected ? -1.0F : 1.0F));
        if (reuse) {
            std::array<std::uint32_t, 2U> counts{};
            CHECK(reuse_readback->read(0U, std::as_writable_bytes(std::span{counts})));
            CHECK(counts[0] == (test_epoch == 3U ? 0U : 1U));
            CHECK(counts[1] == (test_epoch == 3U ? 1U : 0U));
            if (test_epoch == 1U) first_radiance = diffuse_radiance;
            if (test_epoch < 7U) CHECK(first_radiance == diffuse_radiance);
        }
    }
    CHECK(device->wait_idle());

    std::cout << (reuse ? "Executed cache and invalidation fixture on " : "Executed production diffuse-GI shader on ")
              << backend_name(device->backend())
              << (expect_hit ? " with a committed hit and blocked sky radiance.\n"
                             : " with a ray miss and visible sky radiance.\n");
    return 0;
#endif
}

#undef CHECK
