#pragma once

#include "directional_shadow_tiles.hpp"
#include <vice/render/rhi.hpp>

namespace vice::runtime::detail {

// Must be inside a depth pass that loads the last successfully completed map.
// Consecutive horizontal tiles share a draw. Restore the full viewport's
// scissor for the original caster shaders; unaffected depth already holds min Z.
inline bool clear_directional_shadow_tiles(render::CommandList& commands, render::GraphicsPipeline& pipeline,
                                           ShadowTiles mask, std::uint32_t extent) {
    if (extent == 0U || extent % shadow_tiles_per_axis != 0U || !commands.set_graphics_pipeline(pipeline))
        return false;
    const auto size = extent / shadow_tiles_per_axis;
    for (unsigned y=0U; y<shadow_tiles_per_axis; ++y) {
        unsigned x=0U;
        const auto bits=mask>>(y*shadow_tiles_per_axis);
        while (x<shadow_tiles_per_axis) {
            if (!(bits & (1U<<x))) { ++x; continue; }
            const auto first=x++;
            while (x<shadow_tiles_per_axis && (bits & (1U<<x))) ++x;
            if (!commands.set_scissor_rect({
                .x=static_cast<std::int32_t>(first*size), .y=static_cast<std::int32_t>(y*size),
                .width=(x-first)*size, .height=size}) || !commands.draw(3U)) return false;
        }
    }
    return commands.set_scissor_rect({.width=extent,.height=extent});
}
}
