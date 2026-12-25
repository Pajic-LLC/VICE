#include <vice/runtime/render_streaming.hpp>
#include <vice/runtime/local_first_person.hpp>
#include <vice/runtime/visibility.hpp>

#include "runtime_light_transform.hpp"
#include "vehicle_lamp_projection.hpp"

#include <vice/math/math.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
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

// These public, reserved relation types match the upstream vehicle importer
// (vehicle_import_preflight.py / VEHICLE_AUTHORING.md), not any particular
// game, chassis ID, resource name, mesh or material. Ordinary game relations
// must not be able to nominate unrelated city geometry as interactive.
[[nodiscard]] std::vector<world::PersistentId> vehicle_render_children(
    const world::World& world, const world::WorldSnapshot& snapshot,
    const RuntimeRenderResidencyPlan& residency
) {
    using K = world::ComponentValueKind;
    static const auto kind = *world::PersistentId::parse("4a422162-09ab-48e9-a7bd-400100000001");
    static const world::ComponentTypeDesc part{
        {*world::PersistentId::parse("4a422162-09ab-48e9-a7bd-400100000002")}, "Vehicle render part", 1,
        {{1,K::real,"pivot_x"}, {2,K::real,"pivot_y"}, {3,K::real,"pivot_z"},
         {4,K::integer,"wheel_slot"}, {5,K::real,"rest_suspension"}, {6,K::boolean,"roll"}}
    };
    static const world::ComponentTypeDesc steering{
        {*world::PersistentId::parse("4a422162-09ab-48e9-a7bd-400100000003")}, "Steering column", 1,
        {{1,K::real,"pivot_x"}, {2,K::real,"pivot_y"}, {3,K::real,"pivot_z"},
         {4,K::real,"axis_x"}, {5,K::real,"axis_y"}, {6,K::real,"axis_z"},
         {7,K::real,"ratio"}, {8,K::real,"lock"}}
    };
    const bool has_parts = world.component_type(part.id) == part;
    const bool has_steering = world.component_type(steering.id) == steering;
    if (!has_parts && !has_steering) return {};
    const auto entity_less = [](const auto& entity, const world::PersistentId id) {
        return entity.persistent_id.bytes() < id.bytes();
    };
    const auto typed = [&](const world::RelationKey& edge, const world::ComponentTypeDesc& schema) {
        const auto payload = world.relation_component(edge, schema.id);
        return payload && world::valid_component_payload(*payload, schema);
    };
    std::vector<world::PersistentId> claims;
    for (const auto& parent : snapshot.entities) {
        if (!parent.vehicle || !parent.spatial_state || !residency.resident(parent.spatial_state->region)) continue;
        for (const auto& edge : world.relations_for(parent.persistent_id, world::RelationDirection::outgoing, kind)) {
            const bool render_part = has_parts && typed(edge, part);
            const bool column = has_steering && typed(edge, steering);
            if (render_part == column) continue; // Missing or ambiguous authored role.
            const auto child = std::lower_bound(snapshot.entities.begin(), snapshot.entities.end(), edge.object, entity_less);
            if (child == snapshot.entities.end() || child->persistent_id != edge.object ||
                !child->spatial_state || !residency.resident(child->spatial_state->region) ||
                child->rigid_box || child->character || child->vehicle || child->rig_part ||
                child->camera || child->light || child->reflection_probe || child->audio_emitter ||
                child->distance_link || child->powered_hinge || child->dependency || child->character_attachment) continue;
            bool mesh = false, collision = false;
            for (const auto& ref : child->resource_references) {
                mesh |= ref.role == world::ResourceRole::render_mesh && ref.resource.valid();
                collision |= ref.role == world::ResourceRole::static_collision_mesh;
            }
            if (mesh && !collision) claims.push_back(child->persistent_id);
        }
    }
    std::sort(claims.begin(), claims.end(), [](const auto a, const auto b) {return a.bytes() < b.bytes();});
    std::vector<world::PersistentId> children;
    // A render-only child must have a single valid typed vehicle owner.
    for (auto first = claims.begin(); first != claims.end();) {
        const auto last = std::find_if(first, claims.end(), [&](const auto id) {return id != *first;});
        if (last == first + 1) children.push_back(*first);
        first = last;
    }
    return children;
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

[[nodiscard]] bool light_reaches_frustum(
    const RuntimeLight& light,
    const RuntimeVisibilityFrustum& frustum,
    const world::GlobalPosition camera
) noexcept {
    if (light.light.type == world::LightType::directional) return true;

    const double x = light.global_position.x - camera.x;
    const double y = light.global_position.y - camera.y;
    const double z = light.global_position.z - camera.z;
    const bool spot = light.light.type == world::LightType::spot;
    const double angle = spot ? light.light.spot_half_angle_degrees * std::numbers::pi / 180.0 : 0.0;
    const double outer_cosine = std::cos(angle);
    const double outer_sine = std::sin(angle);
    for (const auto& plane : frustum.planes) {
        double reach = light.light.range;
        if (spot) {
            // Support of the range-limited cone, including the apex. The
            // emitter itself can be outside the view while its beam enters it.
            const double axis_alignment = std::clamp<double>(math::dot(plane.normal, light.direction), -1.0, 1.0);
            if (axis_alignment < outer_cosine) {
                const double lateral = std::sqrt(1.0 - axis_alignment * axis_alignment);
                reach *= std::max(0.0, axis_alignment * outer_cosine + lateral * outer_sine);
            }
        }
        const double distance = plane.normal.x*x + plane.normal.y*y + plane.normal.z*z + plane.distance;
        if (distance < -reach) return false;
    }
    return true;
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
    return build_runtime_render_resident_scene(world, 0.0F);
}

RuntimeRenderResidentSceneBuildResult build_runtime_render_resident_scene(
    const world::World& world,
    const float aspect_ratio
) {
    RuntimeRenderResidentSceneBuildResult result;
    result.scene.snapshot = detail::vehicle_lamp_render_snapshot(world);
    auto residency_build = build_runtime_render_residency(result.scene.snapshot);
    if (!residency_build) {
        result.diagnostics = std::move(residency_build.diagnostics);
        return result;
    }
    result.scene.residency = std::move(residency_build.plan);
    const auto camera = world.primary_camera();
    const auto camera_spatial = camera ? local_camera_spatial(world,*camera) : std::nullopt;
    if (camera_spatial) result.scene.interactive_camera_position = camera_spatial->global_position;
    result.scene.additional_interactive_entities =
        vehicle_render_children(world, result.scene.snapshot, result.scene.residency);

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
        if (!entity.material.is_nil()) {
            if (const auto owner=world.find(entity.persistent_id)) material=world.resource_reference(*owner,world::ResourceRole::render_material);
        }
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
            std::optional<world::ResourceId> sky_environment;
            for (const auto& reference : entity.resource_references) {
                if (reference.role == world::ResourceRole::reflection_environment &&
                    reference.resource.valid()) {
                    environment = reference.resource;
                }
                if (reference.role == world::ResourceRole::sky_environment && reference.resource.valid()) {
                    sky_environment = reference.resource;
                }
            }
            if (environment.has_value()) {
                result.scene.reflection_probes.push_back(RuntimeReflectionProbe{
                    .entity = entity.persistent_id,
                    .probe = *entity.reflection_probe,
                    .environment = *environment,
                    .position = entity.spatial_state->global_position,
                    .authored = entity.authored_transform.value_or(world::AuthoredTransform{}),
                    .sky_environment = sky_environment,
                });
            }
        }
    }

    auto& lights = result.scene.lights;
    if (camera_spatial && lights.size() > max_runtime_lights) {
        // Keep directionals and prefer light volumes that can reach the view.
        // Keep distance ranking within each group and as a fallback without a lens.
        const auto camera_position = camera_spatial->global_position;
        auto visible_end = lights.end();
        if (const auto view = primary_camera_view(world, aspect_ratio)) {
            const auto frustum = runtime_visibility_frustum(view->forward, view->up,
                view->camera.vertical_fov_radians, aspect_ratio, view->camera.near_plane, view->camera.far_plane);
            if (valid(frustum)) {
                visible_end = std::partition(lights.begin(), lights.end(), [&](const RuntimeLight& light) {
                    return light_reaches_frustum(light, frustum, camera_position);
                });
            }
        }
        const auto closer = [&](const RuntimeLight& left, const RuntimeLight& right) {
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
        };
        const auto limit = lights.begin() + max_runtime_lights;
        std::partial_sort(lights.begin(), std::min(visible_end, limit), visible_end, closer);
        if (visible_end < limit) {
            std::partial_sort(visible_end, limit, lights.end(), closer);
        }
        lights.resize(max_runtime_lights);
    }
    return result;
}

RuntimeRenderResidentSceneBuildResult build_runtime_render_resident_scene(
    const world::World& world,float aspect_ratio,PresentationProxyRegistry& proxies,
    std::uint64_t activation,std::uint64_t render_frame,ProxyMeshCatalogueView catalogue,
    FinalVisualNodeReader final_nodes) {
    auto result=build_runtime_render_resident_scene(world,aspect_ratio);
    if(!result)return result;
    const auto projection=proxies.project(world,activation,render_frame,catalogue,final_nodes);
    ProxyMeshListReceipt receipt{};
    if(!projection||!apply_presentation_proxy_projection(world,proxies,projection.projection,result.scene.meshes,receipt)){
        result.scene={};result.diagnostics="Runtime presentation proxy scope or mesh-list projection unavailable.";
        return result;
    }
    result.scene.presentation_proxy_receipt=receipt;
    return result;
}

} // namespace vice::runtime
