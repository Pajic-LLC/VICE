#pragma once
#include <vice/rigid_body/ragdoll_session.hpp>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
namespace fixture {
using namespace vice;
using namespace rigid_body;
namespace rd=rigid_body::ragdoll;
inline void check(bool good,const char* message){if(!good)throw std::runtime_error(message);}
inline CharacterDesc capsule(){
    CharacterDesc c{};c.id={1};c.position={0,0,0};c.height=1.2F;c.radius=.22F;return c;
}
// Generic two-link calibration object, not a human or any game asset.
inline rd::Profile profile(){
    rd::Profile p{};p.authored=true;p.rig_node_count=3;p.count=2;
    p.parts[0].node=0;p.parts[0].body={101};p.parts[0].shape={201};
    p.parts[1].node=1;p.parts[1].body={102};p.parts[1].shape={202};
    p.parts[0].authored_shape=BoxShapeDesc{{.15F,.20F,.16F}};
    p.parts[1].authored_shape=BoxShapeDesc{{.15F,.20F,.16F}};
    p.parts[0].body_to_node.position={0,.1F,0};
    p.parts[1].body_to_node.position={0,-.1F,0};
    p.links[0].parent=0;p.links[0].child=1;p.links[0].id={301};
    p.links[0].local_frames[0].anchor={0,.22F,0};
    p.links[0].local_frames[1].anchor={0,-.22F,0};
    p.links[0].swing_half_angle=.7F;p.links[0].twist_min=-.3F;p.links[0].twist_max=.3F;
    p.standing_probe={203};
    p.quiet_ticks=12;p.settle_linear=.55F;p.settle_angular=.9F;
    p.max_recover_planar_distance=1.5F;p.max_recover_vertical_distance=1.5F;
    p.recover_ground_probe=1.1F;p.placement_slop=.015F;return p;
}
inline std::array<rd::Pose,2> poses(){
    // Both virtual COMs share an already tilted visual articulation;
    // exactly coincident authored anchor frames, no artificial impulse.
    const math::Quat q{0,0,.25881905F,.96592583F};
    const math::Vec3 root{0,.65F,0};
    return {{{root,q},{rd::detail::add(root,rd::detail::rotate(q,{0,.44F,0})),q}}};
}
inline bool nobody(math::Vec3,float,float){return true;}
inline bool initial_clear(std::span<const rd::Pose>,std::span<const rd::Part>){return true;}
} // namespace fixture
