#pragma once
#include <vice/world/world.hpp>

namespace vice::runtime::detail {
// Shared by direct and resident rendering. Only the ephemeral projection changes:
// physics, authored source, checkpoints and non-lamp materials remain untouched.
[[nodiscard]] world::WorldSnapshot vehicle_lamp_render_snapshot(const world::World&);
}
