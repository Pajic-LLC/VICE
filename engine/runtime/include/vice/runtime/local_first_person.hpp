#pragma once

#include <vice/runtime/module_api.hpp>
#include <vice/world/world.hpp>

#include <cmath>
#include <optional>

namespace vice::runtime {

struct LocalFirstPersonView {
    world::PersistentId camera{}, viewer{};
    world::SpatialState spatial{};
    world::AuthoredTransform transform{};
    std::uint64_t world_ticks{};
    const world::World* owner{};
};

namespace local_view_detail {

inline world::PersistentId id(module::EntityId value) noexcept {
    world::PersistentId::Bytes bytes{};
    for (std::size_t i=0; i<bytes.size(); ++i) bytes[i]=value.bytes[i];
    return world::PersistentId{bytes};
}
inline bool unit(world::AuthoredRotation q) noexcept {
    const float length=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
    return std::isfinite(length) && std::abs(length-1.F)<=1e-4F;
}
inline world::AuthoredRotation rotate(world::AuthoredRotation a, world::AuthoredRotation b) noexcept {
    return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
            a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,
            a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
inline world::GlobalPosition translate(
    world::GlobalPosition p, world::AuthoredRotation q, module::Vector3 v
) noexcept {
    const float x=2*(q.y*v.z-q.z*v.y), y=2*(q.z*v.x-q.x*v.z), z=2*(q.x*v.y-q.y*v.x);
    return {p.x+v.x+q.w*x+q.y*z-q.z*y, p.y+v.y+q.w*y+q.z*x-q.x*z,
            p.z+v.z+q.w*z+q.x*y-q.y*x};
}
inline bool available(const world::World& world, world::EntityId entity) noexcept {
    return !world.dependency(entity) || world.dependency_available(entity);
}

} // namespace local_view_detail

// The launcher calls this only after the last physics and presentation steps.
[[nodiscard]] inline std::optional<LocalFirstPersonView> resolve_local_first_person(
    const world::World& world, const module::LocalFirstPersonRequest& request
) noexcept {
    using namespace local_view_detail;
    if (request.size!=sizeof(request) || request.world_ticks!=world.world_clock().ticks)
        return std::nullopt;
    const auto camera=world.find(id(request.camera)), actor=world.find(id(request.actor));
    if (!camera || !actor || *camera==*actor || world.primary_camera()!=camera ||
        !world.character(*actor) || !available(world,*actor) || !available(world,*camera))
        return std::nullopt;
    auto spatial=world.spatial_state(*camera);
    const auto rider=world.spatial_state(*actor);
    const auto lens=world.camera(*camera);
    auto transform=world.authored_transform(*camera).value_or(world::AuthoredTransform{});
    if (!spatial || !rider || !lens || spatial->region!=rider->region || !world::valid(*lens) ||
        !world::finite(spatial->global_position) || !world::valid(transform))
        return std::nullopt;
    const auto seat=world.character_attachment(*actor);
    const auto carrier_id=id(request.carrier);
    const auto eye=request.carrier_local_eye;
    if (carrier_id.is_nil()) {
        // Preserve the prepared walking camera when no vehicle is occupied.
        if (seat || eye.x!=0.F || eye.y!=0.F || eye.z!=0.F) return std::nullopt;
    } else {
        const auto car=world.find(carrier_id);
        if (!seat || seat->carrier!=carrier_id || !car || *car==*camera || *car==*actor ||
            !world.vehicle(*car) || !available(world,*car)) return std::nullopt;
        const auto anchor=world.spatial_state(*car);
        const auto body=world.authored_transform(*car);
        const auto& q=request.carrier_local_rotation;
        const world::AuthoredRotation look{q[0],q[1],q[2],q[3]};
        const auto distance=std::hypot(eye.x-seat->offset.x,eye.y-seat->offset.y,eye.z-seat->offset.z);
        if (!anchor || !body || anchor->region!=spatial->region || !unit(body->rotation) ||
            !unit(look) || !std::isfinite(distance) || distance>1.65F ||
            std::hypot(eye.x,eye.y,eye.z)>20.F) return std::nullopt;
        // Character attachments use physical metres, even for a scaled collider.
        spatial->global_position=translate(anchor->global_position,body->rotation,eye);
        transform.rotation=rotate(body->rotation,look);
        if (!world::finite(spatial->global_position) || !world::valid(transform)) return std::nullopt;
    }
    return LocalFirstPersonView{
        id(request.camera),id(request.actor),*spatial,transform,request.world_ticks,&world};
}

class ScopedLocalFirstPerson final {
public:
    ScopedLocalFirstPerson(const world::World& world,const std::optional<LocalFirstPersonView>& view) noexcept
        : world_{&world}, data_{view ? &*view : nullptr}, prior_{current_} { current_=this; }
    ScopedLocalFirstPerson(const world::World&,std::optional<LocalFirstPersonView>&&)=delete;
    ScopedLocalFirstPerson(const ScopedLocalFirstPerson&)=delete;
    ScopedLocalFirstPerson& operator=(const ScopedLocalFirstPerson&)=delete;
    ~ScopedLocalFirstPerson() { current_=prior_; }

    [[nodiscard]] static const LocalFirstPersonView* current(
        const world::World& world,world::PersistentId camera
    ) noexcept {
        if (!current_ || current_->world_!=&world || !current_->data_) return nullptr;
        const auto* view=current_->data_;
        return view->owner==&world && view->camera==camera &&
            view->world_ticks==world.world_clock().ticks ? view : nullptr;
    }

private:
    const world::World* world_;
    const LocalFirstPersonView* data_;
    const ScopedLocalFirstPerson* prior_;
    inline static thread_local const ScopedLocalFirstPerson* current_{};
};

[[nodiscard]] inline std::optional<world::SpatialState> local_camera_spatial(
    const world::World& world,world::EntityId camera
) noexcept {
    const auto id=world.persistent_id(camera);
    if (id) if (const auto* view=ScopedLocalFirstPerson::current(world,*id)) return view->spatial;
    return world.spatial_state(camera);
}
[[nodiscard]] inline std::optional<world::AuthoredTransform> local_camera_transform(
    const world::World& world,world::EntityId camera
) noexcept {
    const auto id=world.persistent_id(camera);
    if (id) if (const auto* view=ScopedLocalFirstPerson::current(world,*id)) return view->transform;
    return world.authored_transform(camera);
}
[[nodiscard]] inline bool primary_local_view_hides(
    world::PersistentId viewer,world::PersistentId entity,std::optional<world::RigPart> rig,
    float distance,float radius
) noexcept {
    if (viewer.is_nil()) return false;
    if (viewer==entity) return true; // Monolithic actor: hide its own primary mesh.
    return rig && rig->root==viewer && std::isfinite(distance) && std::isfinite(radius) &&
        radius>=0.F && distance<=radius+.20F;
}

} // namespace vice::runtime
