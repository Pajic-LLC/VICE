#include <vice/render/shader_asset.hpp>
#include <vice/runtime/ray_reflection_history.hpp>
#include <vice/runtime/ray_reflections.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "CHECK failed at line " << __LINE__ << ": " #condition << '\n'; \
        return __LINE__; \
    } \
} while (false)

namespace {

using namespace vice;

[[nodiscard]] render::ShaderBindingKey binding(
    const render::ShaderRegisterClass register_class,
    const std::uint32_t slot
) noexcept {
    return {
        .register_class = register_class,
        .binding = slot,
        .space = 0U,
        .array_element = 0U,
    };
}

[[nodiscard]] bool near(
    const float left,
    const float right,
    const float epsilon = 0.02F
) noexcept {
    return std::isfinite(left) && std::abs(left - right) <= epsilon;
}

} // namespace

int main() {
#if !defined(VICE_RUNTIME_RAY_REFLECTION_HISTORY_MANIFEST) || \
    !defined(VICE_RUNTIME_RAY_REFLECTION_VALIDATION_READBACK_MANIFEST)
    return 0;
#else
    using namespace vice;
    using namespace vice::render;
    using namespace vice::runtime;

    auto device = Device::create();
    CHECK(device != nullptr);

    RuntimeRayReflectionHistoryPass history_pass;
    std::string diagnostics;
    CHECK(history_pass.initialize(
        *device,
        VICE_RUNTIME_RAY_REFLECTION_HISTORY_MANIFEST,
        &diagnostics
    ));
    CHECK(history_pass.available());
    CHECK(diagnostics.empty());

    auto readback_shader = load_cooked_shader(
        *device,
        VICE_RUNTIME_RAY_REFLECTION_VALIDATION_READBACK_MANIFEST
    );
    CHECK(readback_shader);
    CHECK(readback_shader.compute_thread_group_size.has_value());
    auto readback_pipeline = device->create_compute_pipeline(ComputePipelineDesc{
        .compute_shader = readback_shader.module.get(),
        .thread_group_size = *readback_shader.compute_thread_group_size,
        .debug_name = "reflection history validation readback",
    });
    CHECK(readback_pipeline != nullptr);

    auto radiance = device->create_texture(TextureDesc{
        .width = 1U,
        .height = 1U,
        .format = TextureFormat::rgba16_float,
        .usage = TextureUsage::sampled | TextureUsage::storage | TextureUsage::copy_destination,
        .debug_name = "reflection history validation radiance",
    });
    auto previous_color = device->create_texture(TextureDesc{
        .width = 1U,
        .height = 1U,
        .format = TextureFormat::rgba16_float,
        .usage = TextureUsage::sampled | TextureUsage::copy_destination,
        .debug_name = "reflection history validation previous color",
    });
    auto previous_depth = device->create_texture(TextureDesc{
        .width = 1U,
        .height = 1U,
        .format = TextureFormat::depth32_float,
        .usage = TextureUsage::depth_attachment | TextureUsage::sampled,
        .debug_name = "reflection history validation previous depth",
    });
    CHECK(radiance != nullptr && previous_color != nullptr && previous_depth != nullptr);

    constexpr std::array<std::uint16_t, 4> current_radiance{
        0x3400U, 0x3800U, 0x3C00U, 0x3C00U
    };
    constexpr std::array<std::uint16_t, 4> previous_radiance{
        0x3A00U, 0x3400U, 0x3000U, 0x3C00U
    };
    CHECK(radiance->write_2d(
        std::as_bytes(std::span{current_radiance}),
        sizeof(current_radiance)
    ));
    CHECK(previous_color->write_2d(
        std::as_bytes(std::span{previous_radiance}),
        sizeof(previous_radiance)
    ));

    constexpr float previous_device_depth = 0.5F;
    auto depth_commands = device->create_command_list();
    CHECK(depth_commands != nullptr);
    CHECK(depth_commands->begin_depth_render_pass(
        *previous_depth,
        previous_device_depth,
        true
    ));
    CHECK(depth_commands->end_render_pass());
    const SubmissionId depth_submission = device->submit(std::move(depth_commands));
    CHECK(depth_submission != invalid_submission);
    CHECK(device->wait_for_submission(depth_submission));

    const RuntimeRayReflectionHit committed_hit{
        .world_position = {-3.0F, -4.0F, 5.5F},
        .instance_id_plus_one = 43U,
    };
    auto hit_upload = device->create_buffer(BufferDesc{
        .size = sizeof(committed_hit),
        .usage = BufferUsage::copy_source,
        .memory = MemoryLocation::cpu_to_gpu,
        .debug_name = "reflection history validation hit upload",
    });
    auto hits = device->create_buffer(BufferDesc{
        .size = sizeof(committed_hit),
        .usage = BufferUsage::storage | BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "reflection history validation hits",
    });
    CHECK(hit_upload != nullptr && hits != nullptr);
    CHECK(hit_upload->write(0U, std::as_bytes(std::span{&committed_hit, 1U})));

    const world::GlobalPosition previous_origin{1.0e12, -2.0e12, 3.0e12};
    const world::GlobalPosition current_origin{1.0e12 + 3.0, -2.0e12 + 4.0, 3.0e12 - 5.0};
    const auto constants = make_runtime_ray_reflection_history_constants(
        math::identity(),
        1U,
        1U,
        true,
        current_origin,
        previous_origin
    );
    CHECK(constants.has_value());
    CHECK(near(constants->current_to_previous_origin[0], 3.0F));
    CHECK(near(constants->current_to_previous_origin[1], 4.0F));
    CHECK(near(constants->current_to_previous_origin[2], -5.0F));

    auto probe = device->create_buffer(BufferDesc{
        .size = 4U * sizeof(float),
        .usage = BufferUsage::storage | BufferUsage::copy_source,
        .memory = MemoryLocation::gpu_only,
        .debug_name = "reflection history validation probe",
    });
    auto readback = device->create_buffer(BufferDesc{
        .size = 4U * sizeof(float),
        .usage = BufferUsage::copy_destination,
        .memory = MemoryLocation::gpu_to_cpu,
        .debug_name = "reflection history validation readback",
    });
    CHECK(probe != nullptr && readback != nullptr);

    std::array<float, 4> resolved{};
    auto execute = [&](const RuntimeRayReflectionHistoryConstants& frame) -> int {
        auto commands = device->create_command_list();
        CHECK(commands != nullptr);
        CHECK(commands->copy_buffer(*hit_upload, 0U, *hits, 0U, sizeof(committed_hit)));
        CHECK(history_pass.dispatch(
            *commands,
            *radiance,
            *hits,
            *previous_color,
            *previous_depth,
            frame,
            &diagnostics
        ));
        CHECK(diagnostics.empty());

        CHECK(commands->set_compute_pipeline(*readback_pipeline));
        CHECK(commands->set_compute_texture(
            binding(ShaderRegisterClass::shader_resource, 0U),
            *radiance
        ));
        CHECK(commands->set_compute_storage_buffer(
            binding(ShaderRegisterClass::unordered_access, 0U),
            *probe,
            BufferViewDesc{
                .offset = 0U,
                .size = 4U * sizeof(float),
                .structure_stride = 4U * sizeof(float),
            }
        ));
        CHECK(commands->dispatch({.group_count_x = 1U, .group_count_y = 1U, .group_count_z = 1U}));
        CHECK(commands->copy_buffer(*probe, 0U, *readback, 0U, 4U * sizeof(float)));

        const SubmissionId submission = device->submit(std::move(commands));
        CHECK(submission != invalid_submission);
        CHECK(device->wait_for_submission(submission));


        CHECK(readback->read(0U, std::as_writable_bytes(std::span{resolved})));
        return 0;
    };
    CHECK(execute(*constants) == 0);
    CHECK(near(resolved[0], 0.75F));
    CHECK(near(resolved[1], 0.25F));
    CHECK(near(resolved[2], 0.125F));
    CHECK(near(resolved[3], 1.0F));
    CHECK(device->wait_idle());

    // The first frame initializes the table, the next one seeds it from
    // opaque scene color. Then force an offscreen reprojection with a
    // different camera origin. Only a valid world-space hit can recover it.
    CHECK(history_pass.initialize(*device, VICE_WORLD_HISTORY_MANIFEST, &diagnostics));
    auto visible = *constants;
    visible.current_to_previous_origin[3] = 1.0F;
    auto hidden = visible;
    hidden.previous_view_projection(0U, 3U) = 10.0F;
    hidden.current_to_previous_origin[0] = 0.0F;
    hidden.current_to_previous_origin[1] = 0.0F;
    hidden.current_to_previous_origin[2] = 0.0F;
    constexpr std::array<std::uint16_t, 4> opaque{0x3A00U, 0x3400U, 0x3000U, 0U};
    constexpr std::array<std::uint16_t, 4> missing{0U, 0U, 0U, 0xBC00U};
    CHECK(previous_color->write_2d(std::as_bytes(std::span{opaque}), sizeof(opaque)));
    auto run = [&](const auto& frame, float expected) -> int {
        CHECK(radiance->write_2d(std::as_bytes(std::span{missing}), sizeof(missing)));
        CHECK(execute(frame) == 0);
        CHECK(near(resolved[3], expected));
        CHECK(near(resolved[0], expected > 0.0F ? 0.75F : 0.0F));
        return 0;
    };
    CHECK(run(visible, 2.0F) == 0);
    CHECK(run(visible, 2.0F) == 0);
    auto moved = committed_hit;
    moved.world_position[0] -= 1.0F;
    hidden.current_to_previous_origin[0] = 1.0F;
    CHECK(hit_upload->write(0U, std::as_bytes(std::span{&moved, 1U})));
    CHECK(run(hidden, 2.0F) == 0);
    CHECK(run(hidden, -1.0F) == 0); // no recursive copying of cached hits
    CHECK(hit_upload->write(0U, std::as_bytes(std::span{&committed_hit, 1U})));
    CHECK(run(visible, 2.0F) == 0);
    ++moved.instance_id_plus_one;
    CHECK(hit_upload->write(0U, std::as_bytes(std::span{&moved, 1U})));
    CHECK(run(hidden, -1.0F) == 0);
    auto cut = visible;
    cut.target_size_history[2] = 0.0F;
    CHECK(run(cut, -1.0F) == 0);
    CHECK(run(hidden, -1.0F) == 0);
    CHECK(device->wait_idle());

    std::cout << "Executed production reflection-history reconstruction on "
              << backend_name(device->backend())
              << " with nonzero large-world origin rebasing.\n";
    return 0;
#endif
}

#undef CHECK
