#pragma once
#include <vice/world/presentation.hpp>
#include <string>

namespace vice::rigid_body {
// Authored by a trusted game/content pipeline against one exact rig/clip.
// surface_clearance is the smallest validated distance from this between-joint
// point to the complete deformed surface across the authored tick range; the
// box diagonal must fit inside it. These fields are NOT a force or hit event.
struct ClipContactProfile {
    world::ResourceId rig{};
    std::uint32_t clip=0,from_node=0,to_node=0,first_tick=0,end_tick=0;
    std::string clip_name;
    double duration=0;
    float fraction=0,half_extent=0,surface_clearance=0,max_step=0;
};
struct ClipContactReceipt {
    world::PersistentId actor{},target{};
    std::uint64_t activation=0,step=0;
    bool solver_contact=false;
};
} // namespace vice::rigid_body
