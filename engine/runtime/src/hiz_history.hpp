#pragma once

#include <vice/runtime/post_process.hpp>
#include <vice/runtime/scene.hpp>

#include <cmath>
#include <cstdint>
#include <span>
#include <unordered_map>

namespace vice::runtime::detail {

struct RuntimeHiZCameraSnapshot {
    world::PersistentId entity{};
    world::GlobalPosition global_position{};
    math::Vec3 forward{0.0F, 0.0F, -1.0F};
    math::Vec3 up{0.0F, 1.0F, 0.0F};
    math::Mat4 camera_relative_view_projection{};
    float vertical_fov_radians = 0.0F;
    float aspect_ratio = 0.0F;
    float near_plane = 0.0F;
    float far_plane = 0.0F;
    bool valid = false;
};

struct RuntimeHiZInstanceKey {
    world::PersistentId entity{};
    world::ResourceId mesh{};
    std::uint32_t node = render::virtual_geometry_invalid_node;

    friend bool operator==(const RuntimeHiZInstanceKey&, const RuntimeHiZInstanceKey&) = default;
};

struct RuntimeHiZInstanceKeyHash {
    std::size_t operator()(const RuntimeHiZInstanceKey& key) const noexcept {
        const auto entity = world::PersistentIdHash{}(key.entity);
        const auto mesh = world::ResourceIdHash{}(key.mesh);
        return entity ^ (mesh + 0x9e3779b9U + (entity << 6U) + (entity >> 2U)) ^ key.node;
    }
};

struct RuntimeHiZInstanceSnapshot {
    std::optional<world::ResourceId> material;
    world::SpatialState spatial{};
    world::AuthoredTransform authored{};
    std::uint64_t geometry_fingerprint = 0U;

    friend bool operator==(const RuntimeHiZInstanceSnapshot&, const RuntimeHiZInstanceSnapshot&) = default;
};

class RuntimeHiZHistory final {
public:
    [[nodiscard]] bool usable(
        const world::PersistentId camera_entity,
        const world::GlobalPosition camera_global_position,
        const math::Vec3 camera_forward,
        const math::Vec3 camera_up,
        const world::Camera& camera,
        const float aspect_ratio,
        const std::span<const RenderMeshInstance> instances,
        const std::span<const std::uint64_t> geometry_fingerprints = {}
    ) const noexcept {
        if (!camera_.valid || camera_.entity != camera_entity ||
            !world::finite(camera_global_position) || !std::isfinite(aspect_ratio) ||
            aspect_ratio <= 0.0F || !std::isfinite(camera.vertical_fov_radians) ||
            !std::isfinite(camera.near_plane) || !std::isfinite(camera.far_plane)) {
            return false;
        }

        const double dx = camera_global_position.x - camera_.global_position.x;
        const double dy = camera_global_position.y - camera_.global_position.y;
        const double dz = camera_global_position.z - camera_.global_position.z;
        const double distance = std::hypot(std::hypot(dx, dy), dz);
        if (!std::isfinite(distance) ||
            distance > static_cast<double>(runtime_taa_camera_cut_distance)) {
            return false;
        }

        const auto current_forward = math::normalize(camera_forward);
        const auto current_up = math::normalize(camera_up);
        if (math::dot(current_forward, camera_.forward) < runtime_taa_camera_cut_forward_dot ||
            math::dot(current_up, camera_.up) < runtime_taa_camera_cut_forward_dot) {
            return false;
        }

        constexpr float projection_epsilon = 0.00001F;
        if (std::abs(camera.vertical_fov_radians - camera_.vertical_fov_radians) > projection_epsilon ||
            std::abs(aspect_ratio - camera_.aspect_ratio) > projection_epsilon ||
            std::abs(camera.near_plane - camera_.near_plane) > projection_epsilon ||
            std::abs(camera.far_plane - camera_.far_plane) > projection_epsilon) {
            return false;
        }

        if (instances.size() != instances_.size() ||
            (!geometry_fingerprints.empty() && geometry_fingerprints.size() != instances.size())) return false;
        for (std::size_t i = 0U; i < instances.size(); ++i) {
            const auto& instance = instances[i];
            const auto found = instances_.find(
                RuntimeHiZInstanceKey{instance.entity, instance.mesh, instance.geometry_node_index});
            if (found == instances_.end()) return false;
            const RuntimeHiZInstanceSnapshot current{
                .material = instance.material,
                .spatial = instance.spatial,
                .authored = instance.authored,
                .geometry_fingerprint = geometry_fingerprints.empty() ? 0U : geometry_fingerprints[i],
            };
            if (found->second != current) return false;
        }
        return true;
    }

    void commit(
        const world::PersistentId camera_entity,
        const world::GlobalPosition camera_global_position,
        const math::Vec3 camera_forward,
        const math::Vec3 camera_up,
        const world::Camera& camera,
        const float aspect_ratio,
        const math::Mat4& camera_relative_view_projection,
        const std::span<const RenderMeshInstance> instances,
        const std::span<const std::uint64_t> geometry_fingerprints = {}
    ) {
        if (!geometry_fingerprints.empty() && geometry_fingerprints.size() != instances.size()) {
            reset();
            return;
        }
        camera_ = RuntimeHiZCameraSnapshot{
            .entity = camera_entity,
            .global_position = camera_global_position,
            .forward = math::normalize(camera_forward),
            .up = math::normalize(camera_up),
            .camera_relative_view_projection = camera_relative_view_projection,
            .vertical_fov_radians = camera.vertical_fov_radians,
            .aspect_ratio = aspect_ratio,
            .near_plane = camera.near_plane,
            .far_plane = camera.far_plane,
            .valid = true,
        };
        instances_.clear();
        instances_.reserve(instances.size());
        for (std::size_t i = 0U; i < instances.size(); ++i) {
            const auto& instance = instances[i];
            const bool inserted = instances_.try_emplace(
                RuntimeHiZInstanceKey{instance.entity, instance.mesh, instance.geometry_node_index},
                RuntimeHiZInstanceSnapshot{
                    .material = instance.material,
                    .spatial = instance.spatial,
                    .authored = instance.authored,
                    .geometry_fingerprint = geometry_fingerprints.empty() ? 0U : geometry_fingerprints[i],
                }
            ).second;
            if (!inserted) {
                // Reject ambiguous snapshots even when the duplicated draw is identical.
                reset();
                return;
            }
        }
    }

    void reset() noexcept {
        camera_ = {};
        instances_.clear();
    }

    [[nodiscard]] const RuntimeHiZCameraSnapshot& camera() const noexcept {
        return camera_;
    }

private:
    RuntimeHiZCameraSnapshot camera_{};
    std::unordered_map<
        RuntimeHiZInstanceKey,
        RuntimeHiZInstanceSnapshot,
        RuntimeHiZInstanceKeyHash
    > instances_;
};

} // namespace vice::runtime::detail
