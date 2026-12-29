#include <algorithm>
#include <cmath>
#include <vice/presentation/assets.hpp>
#include <vice/presentation/visual_offsets.hpp>
#include <vice/presentation/articulated_pose_overlay.hpp>
namespace vice::presentation {
namespace {
Pose inverse(Pose p) {
    const auto q = p.rotation;
    const double n =
        std::sqrt(double(q.x) * q.x + double(q.y) * q.y + double(q.z) * q.z + double(q.w) * q.w);
    p.rotation = {static_cast<float>(-q.x / n), static_cast<float>(-q.y / n),
                  static_cast<float>(-q.z / n), static_cast<float>(q.w / n)};
    p.scale = 1 / p.scale;
    const auto m = math::rotation(p.rotation);
    const auto t = p.translation;
    p.translation = {-(m(0, 0) * t.x + m(0, 1) * t.y + m(0, 2) * t.z) * p.scale,
                     -(m(1, 0) * t.x + m(1, 1) * t.y + m(1, 2) * t.z) * p.scale,
                     -(m(2, 0) * t.x + m(2, 1) * t.y + m(2, 2) * t.z) * p.scale};
    return p;
}
bool finite(const Pose &p) {
    return std::isfinite(p.translation.x) && std::isfinite(p.translation.y) &&
           std::isfinite(p.translation.z) && std::isfinite(p.rotation.x) &&
           std::isfinite(p.rotation.y) && std::isfinite(p.rotation.z) &&
           std::isfinite(p.rotation.w) && std::isfinite(p.scale) && p.scale > 0 && p.scale <= 1e6F;
}
bool apply_solver_frame(const Rig& rig, const std::vector<Pose>& sampled, world::PersistentId actor,
                        world::EntityId root, world::ResourceId admitted, std::uint64_t activation,
                        std::uint64_t solver_tick, const world::SpatialState& position,
                        world::GlobalPosition domain_origin, world::AuthoredRotation rotation,
                        std::span<const world::ArticulatedNodePose> nodes, std::vector<Pose>& out) {
    articulated::Frame frame;
    frame.admitted_rig=admitted;frame.actor=actor;
    frame.actor_generation=(static_cast<std::uint64_t>(root.index)<<32U)|root.generation;
    frame.activation=activation;frame.solver_tick=solver_tick;
    frame.domain_region=frame.actor_region=position.region;frame.domain_origin=domain_origin;
    frame.actor_root=position.global_position;
    frame.actor_rotation={rotation.x,rotation.y,rotation.z,rotation.w};
    std::array<articulated::DomainNodePose,articulated::max_driven_nodes> inputs{};
    if(nodes.size()>inputs.size())return false;
    for(std::size_t i=0;i<nodes.size();++i){
        const auto& n=nodes[i];inputs[i]={n.node,n.domain_position,n.domain_rotation};
    }
    articulated::Overlay overlay;
    if(!articulated::apply(rig,sampled,frame,std::span{inputs.data(),nodes.size()},overlay))return false;
    out=std::move(overlay.poses);return true;
}
} // namespace
bool sample_world_pose(const world::World &w, world::EntityId root, const Rig &rig,
                       std::uint32_t clip, double time, std::vector<Pose> &out) {
    auto player=w.animation(root);
    if(!player) return false;
    player->clip=clip;player->time=time;
    return sample_world_pose(w,root,rig,*player,out);
}
bool sample_world_pose(const world::World &w, world::EntityId root, const Rig &rig,
                       const world::AnimationPlayer &intent, std::vector<Pose> &out) {
    if(intent.rig!=rig.id) return false;
    const auto *player=&intent;
    const auto clip=intent.clip;const auto time=intent.time;
    std::vector<Pose> sampled;
    if (!(player->blend_weight > 0
          ? sample_blended_pose(rig, clip, time, player->blend_clip, player->blend_time,
                                 player->blend_weight, sampled)
          : sample_pose(rig, clip, time, sampled)))
        return false;
    const auto id = w.persistent_id(root);
    if (!id)
        return false;
    if(const auto physical=w.articulated_pose(root)){
        const auto position=w.spatial_state(root);const auto region=position?w.region(position->region):std::nullopt;
        const auto transform=w.authored_transform(root).value_or(world::AuthoredTransform{});
        if(physical->phase!=world::ArticulatedPosePhase::live||!position||!region||physical->rig!=rig.id||
           w.has_physical_rig_bindings(*id)||transform.scale.x!=1||transform.scale.y!=1||transform.scale.z!=1)return false;
        return apply_solver_frame(rig, sampled, *id, root, physical->rig, physical->activation,
                                  physical->solver_tick, *position, region->origin, transform.rotation,
                                  physical->nodes, out);
    }
    const auto bindings = w.physical_rig_bindings(*id);
    if (bindings.empty()) {
        out = std::move(sampled);
        return true;
    }
    const auto root_position = w.spatial_state(root);
    const auto root_transform = w.authored_transform(root).value_or(world::AuthoredTransform{});
    if (!root_position || root_transform.scale.x != 1 || root_transform.scale.y != 1 ||
        root_transform.scale.z != 1)
        return false;
    const auto inverse_root = inverse({{},
                                       {root_transform.rotation.x, root_transform.rotation.y,
                                        root_transform.rotation.z, root_transform.rotation.w},
                                       1});
    std::vector<std::optional<Pose>> overrides(sampled.size());
    for (const auto &r : bindings) {
        const auto &b = r.binding;
        const auto body = w.find(r.body);
        const auto position = body ? w.spatial_state(*body) : std::nullopt;
        if (!body || !w.rigid_box(*body) || !position ||
            position->region != root_position->region || b.node >= sampled.size() ||
            overrides[b.node])
            return false;
        const auto t = w.authored_transform(*body).value_or(world::AuthoredTransform{});
        const double x = position->global_position.x - root_position->global_position.x,
                     y = position->global_position.y - root_position->global_position.y,
                     z = position->global_position.z - root_position->global_position.z;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
            std::max({std::abs(x), std::abs(y), std::abs(z)}) > 1e6)
            return false;
        const Pose relative_body{
            {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)},
            {t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w},
            1};
        const Pose offset{{b.translation[0], b.translation[1], b.translation[2]},
                          {b.rotation[0], b.rotation[1], b.rotation[2], b.rotation[3]},
                          1};
        auto pose = compose(inverse_root, compose(relative_body, offset));
        pose.scale = sampled[b.node].scale;
        overrides[b.node] = pose;
    }
    std::vector<Pose> result;
    result.reserve(sampled.size());
    for (std::size_t i = 0; i < sampled.size(); ++i) {
        const auto parent = rig.nodes[i].parent;
        const auto local =
            parent < 0 ? sampled[i]
                       : compose(inverse(sampled[static_cast<std::size_t>(parent)]), sampled[i]);
        auto pose = overrides[i].value_or(
            parent < 0 ? local : compose(result[static_cast<std::size_t>(parent)], local));
        if (!finite(pose))
            return false;
        result.push_back(pose);
    }
    out = std::move(result);
    return true;
}
bool sample_world_render_pose(const world::World& w, world::EntityId root, const Rig& rig,
                             const world::AnimationPlayer& intent, std::vector<Pose>& out) {
    const auto release=w.articulated_render_return(root);
    const auto current=w.animation(root);
    const auto blend=release && current && *current==intent ? release : std::nullopt;
    const auto hold=blend ? std::optional{blend->source}:w.articulated_render_hold(root);
    if (!hold) return sample_world_visual_pose(w, root, rig, intent, out);
    const auto actor = w.persistent_id(root);
    const auto spatial = w.spatial_state(root);
    const auto region = spatial ? w.region(spatial->region) : std::nullopt;
    const auto tr = w.authored_transform(root).value_or(world::AuthoredTransform{});
    if (!actor || !spatial || !region || hold->base.rig != rig.id || intent.rig != rig.id ||
        hold->captured_root.region != spatial->region || tr.scale.x != 1 || tr.scale.y != 1 ||
        tr.scale.z != 1 || w.has_physical_rig_bindings(*actor)) return false;
    const auto& base = hold->base;
    std::vector<Pose> sampled, held;
    if (!(base.blend_weight > 0 ?
          sample_blended_pose(rig, base.clip, base.time, base.blend_clip, base.blend_time,
                              base.blend_weight, sampled) : sample_pose(rig, base.clip, base.time, sampled)) ||
        !apply_solver_frame(rig, sampled, *actor, root, rig.id, hold->activation, hold->solver_tick,
                            hold->captured_root, region->origin, hold->captured_rotation, hold->nodes, held)) return false;
    // A verified capsule may already have staged a new root while its rig parts are still
    // pending. Keep the whole held mesh in place, including bones not driven by the solver.
    const auto& a = hold->captured_root.global_position;
    const auto& b = blend ? blend->accepted_root.global_position : spatial->global_position;
    Pose delta{{static_cast<float>(a.x-b.x), static_cast<float>(a.y-b.y), static_cast<float>(a.z-b.z)}, {hold->captured_rotation.x,hold->captured_rotation.y,hold->captured_rotation.z,hold->captured_rotation.w}, 1};
    const auto offset = compose(inverse({{}, {tr.rotation.x,tr.rotation.y,tr.rotation.z,tr.rotation.w}, 1}), delta);
    const bool same_facing = tr.rotation == hold->captured_rotation;
    for (auto& node : held) {
        if (same_facing) {  // Preserve the original translation-only path exactly.
            node.translation.x += offset.translation.x;
            node.translation.y += offset.translation.y;
            node.translation.z += offset.translation.z;
        } else {
            node = compose(offset, node);
        }
        if (!finite(node)) return false;
    }
    if(blend) {
        std::vector<Pose> target;
        if(!sample_world_visual_pose(w,root,rig,intent,target)) return false;
        const double x=blend->fraction;
        const auto weight=static_cast<float>(x*x*x*(10.+x*(-15.+6.*x)));
        // An invalid derived overlay may not withhold the verified, owned animation.
        if(blend_rig_space_poses(rig,held,target,weight,out)) return true;
        out=std::move(target);
        return true;
    }
    out = std::move(held);
    return true;
}
bool sample_world_visual_pose(const world::World& w,world::EntityId root,const Rig& rig,
                              const world::AnimationPlayer& player,std::vector<Pose>& out) {
    std::vector<Pose> sampled;
    if(!sample_world_pose(w,root,rig,player,sampled))return false;
    // A solver-owned character's current physical pose is authoritative.
    // Cosmetic offset submissions are blocked during the lease.
    if(w.articulated_owned(root)){out=std::move(sampled);return true;}
    const auto offsets=w.visual_rotations(root);
    if(offsets.empty()){out=std::move(sampled);return true;}
    const auto id=w.persistent_id(root);
    if(!id)return false;
    const auto physical=w.physical_rig_bindings(*id);
    std::vector<std::uint32_t> protected_nodes;protected_nodes.reserve(physical.size());
    for(const auto& r:physical)protected_nodes.push_back(r.binding.node);
    std::vector<Pose> visual;
    if(!apply_local_visual_rotation_offsets(rig,sampled,offsets,protected_nodes,visual)){
        // Binding topology can change after an earlier validated submission.
        // Fail closed to the base pose; never break renderer/physics or reuse
        // invalid/stale visual data. A later valid update can submit anew.
        out=std::move(sampled);return true;
    }
    out=std::move(visual);return true;
}
bool sample_world_visual_pose(const world::World& w,world::EntityId root,const Rig& rig,
                              std::uint32_t clip,double time,std::vector<Pose>& out) {
    auto p=w.animation(root);if(!p)return false;p->clip=clip;p->time=time;
    return sample_world_visual_pose(w,root,rig,*p,out);
}
} // namespace vice::presentation
