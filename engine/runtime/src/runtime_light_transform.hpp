#pragma once

#include <vice/runtime/scene.hpp>

namespace vice::runtime::detail {

[[nodiscard]] RuntimeLight build_runtime_light(
    world::PersistentId entity,
    const world::Light& light,
    world::GlobalPosition position,
    world::AuthoredRotation rotation
) noexcept;

} // namespace vice::runtime::detail
