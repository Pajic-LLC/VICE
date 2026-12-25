#pragma once
// Generic pure presentation helper. Not a world component, SDK command,
// physics control, persistent state or renderer integration.
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>
#include <vice/presentation/assets.hpp>

namespace vice::presentation {
using LocalVisualRotationOffset=world::LocalVisualRotationOffset;
inline constexpr std::size_t max_visual_rotation_offsets=world::max_visual_rotation_offsets;
namespace visual_offset_detail {
inline bool valid_quat(math::Quat q) {
    const double n=double(q.x)*q.x+double(q.y)*q.y+double(q.z)*q.z+double(q.w)*q.w;
    return std::isfinite(n)&&std::abs(n-1)<=.001;
}
inline bool valid_pose(const Pose& p) {
    return std::isfinite(p.translation.x)&&std::isfinite(p.translation.y)&&std::isfinite(p.translation.z)&&
        valid_quat(p.rotation)&&std::isfinite(p.scale)&&p.scale>1e-6F&&p.scale<=1e6F;
}
inline Pose inverse(Pose p) {
    const auto q=p.rotation;const double n=std::sqrt(double(q.x)*q.x+double(q.y)*q.y+double(q.z)*q.z+double(q.w)*q.w);
    p.rotation={static_cast<float>(-q.x/n),static_cast<float>(-q.y/n),static_cast<float>(-q.z/n),static_cast<float>(q.w/n)};
    p.scale=1/p.scale;
    const auto m=math::rotation(p.rotation);const auto t=p.translation;
    p.translation={-(m(0,0)*t.x+m(0,1)*t.y+m(0,2)*t.z)*p.scale,
                   -(m(1,0)*t.x+m(1,1)*t.y+m(1,2)*t.z)*p.scale,
                   -(m(2,0)*t.x+m(2,1)*t.y+m(2,2)*t.z)*p.scale};
    return p;
}
} // namespace visual_offset_detail
// Applies an explicitly supplied bounded batch to already sampled rig-space
// global poses by reconstructing node-local poses and recomposing descendants.
// The future authoritative engine caller MUST supply its protected physical
// node list, not accept a user/game-provided list. Root nodes, any protected
// node, and any ancestor of a protected node cannot receive offsets. Nothing
// reads/writes World, physics, animation timers or source assets. Output stays
// unchanged on failure; unaffected branches keep exact sampled poses.
[[nodiscard]] inline bool apply_local_visual_rotation_offsets(
    const Rig& rig,std::span<const Pose> sampled,std::span<const LocalVisualRotationOffset> offsets,
    std::span<const std::uint32_t> protected_nodes,std::vector<Pose>& output) {
    using namespace visual_offset_detail;
    const auto count=rig.nodes.size();
    if(!count||count>128||sampled.size()!=count||offsets.size()>max_visual_rotation_offsets||protected_nodes.size()>count)return false;
    std::array<bool,128> protected_ancestors{},seen_protected{},affected{};
    std::array<const LocalVisualRotationOffset*,128> by_node{};
    for(std::size_t i=0;i<count;++i){const auto p=rig.nodes[i].parent;
        if(p<-1||p>=static_cast<int>(i)||!valid_pose(sampled[i]))return false;}
    for(auto n:protected_nodes){
        if(n>=count||seen_protected[n])return false;
        seen_protected[n]=true;
        for(int cur=static_cast<int>(n);cur>=0;cur=rig.nodes[static_cast<std::size_t>(cur)].parent)protected_ancestors[static_cast<std::size_t>(cur)]=true;
    }
    for(const auto& offset:offsets){
        const auto n=offset.node;
        if(n>=count||rig.nodes[n].parent<0||protected_ancestors[n]||by_node[n]||
           !valid_quat(offset.delta)||std::abs(offset.delta.w)<.707F)return false;
        by_node[n]=&offset; // identities also legal; maximum visual delta ~90 degrees
    }
    std::vector<Pose> staged;staged.reserve(count);
    for(std::size_t i=0;i<count;++i){
        const int parent=rig.nodes[i].parent;
        const bool parent_affected=parent>=0&&affected[static_cast<std::size_t>(parent)];
        const auto* change=by_node[i];
        const bool nonidentity=change&&(std::abs(change->delta.x)>1e-7F||std::abs(change->delta.y)>1e-7F||std::abs(change->delta.z)>1e-7F);
        affected[i]=parent_affected||nonidentity;
        if(!affected[i]){staged.push_back(sampled[i]);continue;}
        if(parent<0||protected_ancestors[i])return false; // redundant fail-closed invariant
        const auto parent_index=static_cast<std::size_t>(parent);
        auto local=compose(inverse(sampled[parent_index]),sampled[i]);
        if(nonidentity)local.rotation=compose({{},local.rotation,1},{{},change->delta,1}).rotation;
        auto result=compose(staged[parent_index],local);
        if(!valid_pose(result))return false;
        staged.push_back(result);
    }
    output=std::move(staged);return true;
}
} // namespace vice::presentation
