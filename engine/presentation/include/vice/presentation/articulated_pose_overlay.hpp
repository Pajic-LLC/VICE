#pragma once
// Source-only next-slice palette adapter. Does NOT install a World sidecar,
// update renderer cache, authorize a physics owner or modify an asset.
#include <vice/presentation/assets.hpp>
#include <vice/presentation/visual_offsets.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>
namespace vice::presentation::articulated {
inline constexpr std::size_t max_driven_nodes=16;
struct DomainNodePose {std::uint32_t node=0;math::Vec3 position{};math::Quat rotation{};};
struct Frame {
    world::ResourceId admitted_rig{};
    world::PersistentId actor{};
    std::uint64_t actor_generation=0,activation=0,solver_tick=0;
    world::RegionId domain_region{},actor_region{};
    world::GlobalPosition domain_origin{},actor_root{};
    math::Quat actor_rotation{};
    float actor_scale=1;
};
struct Overlay {
    world::PersistentId actor{};
    std::uint64_t actor_generation=0,activation=0,solver_tick=0;
    std::array<std::uint32_t,max_driven_nodes> protected_nodes{};
    std::size_t protected_count=0;
    std::vector<Pose> poses;
};
namespace detail {
inline bool finite(world::GlobalPosition p) noexcept {
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}
inline bool finite(math::Vec3 p) noexcept{
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}
inline bool units(math::Quat q) noexcept {return visual_offset_detail::valid_quat(q);}
inline bool relative_position(const Frame& f,math::Vec3 node,math::Vec3& out) noexcept{
    // Difference double World origins before adding local solver float.
    // Avoid rounding the complete world coordinate through a float, or
    // adding a small float to a huge origin before subtracting that origin.
    const double x=(f.domain_origin.x-f.actor_root.x)+double(node.x);
    const double y=(f.domain_origin.y-f.actor_root.y)+double(node.y);
    const double z=(f.domain_origin.z-f.actor_root.z)+double(node.z);
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||std::max({std::abs(x),std::abs(y),std::abs(z)})>1e5)return false;
    out={static_cast<float>(x),static_cast<float>(y),static_cast<float>(z)};
    return true;
}
} // namespace detail
// A complete authoritative batch for an exact active actor/rig/solver tick
// must be established by the future host. This pure helper does not read
// Domain, physics or World and cannot itself witness the actual source of a
// submitted pose. On invalid input output stays bit-for-bit unchanged.
[[nodiscard]] inline bool apply(const Rig& rig,std::span<const Pose> sampled,
    const Frame& f,std::span<const DomainNodePose> physical,Overlay& out){
    using visual_offset_detail::valid_pose;
    const auto count=rig.nodes.size();
    if(!rig.id.valid()||f.admitted_rig!=rig.id||f.actor.is_nil()||!f.actor_generation||!f.activation||!f.solver_tick||
       !f.domain_region.valid()||f.domain_region!=f.actor_region||!detail::finite(f.domain_origin)||!detail::finite(f.actor_root)||
       !detail::units(f.actor_rotation)||f.actor_scale!=1||
       !count||count>128||sampled.size()!=count||physical.empty()||physical.size()>max_driven_nodes)return false;
    // Host retains one cache per exact actor generation. A reused cache
    // cannot accept a different actor, old activation, or old/duplicate tick.
    // Reset the cache explicitly on owner teardown/actor generation change.
    if(!out.poses.empty()&&(out.actor!=f.actor||out.actor_generation!=f.actor_generation||
       f.activation<out.activation||f.solver_tick<=out.solver_tick))return false;
    std::array<std::optional<Pose>,128> binding{};
    for(std::size_t i=0;i<count;++i)if(rig.nodes[i].parent<-1||rig.nodes[i].parent>=static_cast<int>(i)||!valid_pose(sampled[i]))return false;
    const auto root_inverse=visual_offset_detail::inverse({{},f.actor_rotation,1});
    Overlay staged;staged.actor=f.actor;staged.actor_generation=f.actor_generation;staged.activation=f.activation;staged.solver_tick=f.solver_tick;
    for(const auto& s:physical){
        if(s.node>=count||binding[s.node]||!detail::finite(s.position)||!detail::units(s.rotation))return false;
        // Physical ownership is admitted only for articulated nodes involved
        // in skinning, not arbitrary render-mesh root nodes.
        bool weighted=false;
        for(const auto& skin:rig.skins)for(const auto& j:skin.joints)if(j.node==s.node)weighted=true;
        if(!weighted)return false;
        math::Vec3 relative{};if(!detail::relative_position(f,s.position,relative))return false;
        auto p=compose(root_inverse,{relative,s.rotation,1});
        p.scale=sampled[s.node].scale;
        if(!valid_pose(p))return false;
        binding[s.node]=p;staged.protected_nodes[staged.protected_count++]=s.node;
    }
    std::sort(staged.protected_nodes.begin(),staged.protected_nodes.begin()+static_cast<std::ptrdiff_t>(staged.protected_count));
    std::array<bool,128> changed{};
    staged.poses.reserve(count);
    for(std::size_t i=0;i<count;++i){
        const int parent=rig.nodes[i].parent;
        if(binding[i]){
            staged.poses.push_back(*binding[i]);changed[i]=true;continue;
        }
        if(parent<0||!changed[static_cast<std::size_t>(parent)]){
            staged.poses.push_back(sampled[i]);continue; // exact unaffected branch
        }
        const auto n=static_cast<std::size_t>(parent);
        auto local=compose(visual_offset_detail::inverse(sampled[n]),sampled[i]);
        auto p=compose(staged.poses[n],local);if(!valid_pose(p))return false;
        changed[i]=true;staged.poses.push_back(p);
    }
    out=std::move(staged);return true;
}
} // namespace vice::presentation::articulated
