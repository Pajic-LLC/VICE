#include <vice/runtime/render_streaming.hpp>

#include "runtime_light_transform.hpp"

#include <vice/math/math.hpp>

#include <algorithm>
#include <optional>
#include <utility>

namespace vice::runtime {
namespace {

[[nodiscard]] math::Vec3 add(const math::Vec3 left, const math::Vec3 right) noexcept {
    return {left.x + right.x, left.y + right.y, left.z + right.z};
}

[[nodiscard]] math::Vec3 scaled(const math::Vec3 value, const float scale) noexcept {
    return {value.x * scale, value.y * scale, value.z * scale};
}

[[nodiscard]] double camera_distance_in_ranges_squared(
    const RuntimeLight& light, const world::GlobalPosition camera
) noexcept {
    const double range = light.light.range;
    const double x = (light.global_position.x - camera.x) / range;
    const double y = (light.global_position.y - camera.y) / range;
    const double z = (light.global_position.z - camera.z) / range;
    return x*x + y*y + z*z;
}

[[nodiscard]] math::Vec3 rotate_vector(
    const world::AuthoredRotation rotation,
    const math::Vec3 value
) noexcept {
    const math::Vec3 axis{rotation.x, rotation.y, rotation.z};
    const float axis_dot = math::dot(axis, value);
    const float axis_length_squared = math::dot(axis, axis);
    return add(
        add(
            scaled(axis, 2.0F * axis_dot),
            scaled(value, rotation.w * rotation.w - axis_length_squared)
        ),
        scaled(math::cross(axis, value), 2.0F * rotation.w)
    );
}

} // namespace

RuntimeLight detail::build_runtime_light(
    const world::PersistentId entity,
    const world::Light& light,
    world::GlobalPosition position,
    const world::AuthoredRotation rotation
) noexcept {
    math::Vec3 direction{};
    if (light.type == world::LightType::directional) {
        direction = math::normalize(rotate_vector(rotation, {0.0F, 0.0F, -1.0F}));
    } else if (light.type == world::LightType::spot) {
        const auto local_axis = math::normalize({light.spot_axis_x, light.spot_axis_y, light.spot_axis_z});
        direction = math::normalize(rotate_vector(rotation, local_axis));
        position.x += direction.x * light.spot_origin_offset;
        position.y += direction.y * light.spot_origin_offset;
        position.z += direction.z * light.spot_origin_offset;
    }
    return RuntimeLight{
        .entity = entity,
        .light = light,
        .position = {static_cast<float>(position.x), static_cast<float>(position.y), static_cast<float>(position.z)},
        .global_position = position,
        .direction = direction,
    };
}

RuntimeRenderResidentSceneBuildResult build_runtime_render_resident_scene(
    const world::World& world
) {
    RuntimeRenderResidentSceneBuildResult result;
    result.scene.snapshot = world.snapshot(world::ComponentPayloadSnapshot::render);
    auto residency_build = build_runtime_render_residency(result.scene.snapshot);
    if (!residency_build) {
        result.diagnostics = std::move(residency_build.diagnostics);
        return result;
    }
    result.scene.residency = std::move(residency_build.plan);
    const auto camera = world.primary_camera();
    const auto camera_spatial = camera ? world.spatial_state(*camera) : std::nullopt;

    for (const auto& entity : result.scene.snapshot.entities) {
        if (!entity.spatial_state.has_value() ||
            !result.scene.residency.resident(entity.spatial_state->region)) {
            continue;
        }

        std::optional<world::ResourceId> mesh;
        std::optional<world::ResourceId> material;
        for (const auto& reference : entity.resource_references) {
            if (!reference.resource.valid()) continue;
            if (reference.role == world::ResourceRole::render_mesh) mesh = reference.resource;
            if (reference.role == world::ResourceRole::render_material) material = reference.resource;
        }
        if(const auto owner=world.find(entity.persistent_id)) material=world.resource_reference(*owner,world::ResourceRole::render_material);
        if (mesh.has_value()) {
            result.scene.meshes.push_back(RenderMeshInstance{
                .entity = entity.persistent_id,
                .mesh = *mesh,
                .material = material,
                .spatial = *entity.spatial_state,
                .authored = entity.authored_transform.value_or(world::AuthoredTransform{}),
            });
        }

        bool supplied = true;
        if (entity.light && entity.light->enabled && entity.dependency) {
            const auto owner = world.find(entity.persistent_id);
            supplied = owner && world.dependency_available(*owner);
        }
        if (entity.light.has_value() && entity.light->enabled && supplied &&
            (camera_spatial || result.scene.lights.size() < max_runtime_lights)) {
            result.scene.lights.push_back(detail::build_runtime_light(
                entity.persistent_id, *entity.light, entity.spatial_state->global_position,
                entity.authored_transform.value_or(world::AuthoredTransform{}).rotation
            ));
        }

        if (entity.reflection_probe.has_value() && entity.reflection_probe->enabled) {
            std::optional<world::ResourceId> environment;
            for (const auto& reference : entity.resource_references) {
                if (reference.role == world::ResourceRole::reflection_environment &&
                    reference.resource.valid()) {
                    environment = reference.resource;
                    break;
                }
            }
            if (environment.has_value()) {
                result.scene.reflection_probes.push_back(RuntimeReflectionProbe{
                    .entity = entity.persistent_id,
                    .probe = *entity.reflection_probe,
                    .environment = *environment,
                    .position = entity.spatial_state->global_position,
                    .authored = entity.authored_transform.value_or(world::AuthoredTransform{}),
                });
            }
        }
    }

    auto& lights = result.scene.lights;
    if (camera_spatial && lights.size() > max_runtime_lights) {
        // Reserve directional light slots and rank local influence by the camera's
        // distance relative to each light's range. Authoring order is irrelevant
        // to which nearby fixtures receive the fixed shader slots.
        const auto camera_position = camera_spatial->global_position;
        std::partial_sort(lights.begin(), lights.begin() + max_runtime_lights, lights.end(),
            [&](const RuntimeLight& left, const RuntimeLight& right) {
                const bool left_directional = left.light.type == world::LightType::directional;
                const bool right_directional = right.light.type == world::LightType::directional;
                if (left_directional != right_directional) return left_directional;
                if (!left_directional) {
                    const auto a = camera_distance_in_ranges_squared(left, camera_position);
                    const auto b = camera_distance_in_ranges_squared(right, camera_position);
                    if (a != b) return a < b;
                    if (left.light.intensity != right.light.intensity) {
                        return left.light.intensity > right.light.intensity;
                    }
                }
                return left.entity.bytes() < right.entity.bytes();
            });
        lights.resize(max_runtime_lights);
    }
    return result;
}

} // namespace vice::runtime
