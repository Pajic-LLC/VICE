#pragma once

#include <vice/rigid_body/rigid_body.hpp>
#include <vice/runtime/water_buoyancy.hpp>

namespace vice::runtime {

// Applies the computed impulse to one dynamic rigid body. The Domain and
// Reality Matrix must refer to the same translated, axis-aligned world frame.
[[nodiscard]] RuntimeWaterBuoyancyResult apply_runtime_water_buoyancy(
    rigid_body::Domain& domain,
    simulation::ParticipantId participant,
    const RuntimeWaterBuoyancyBodyDesc& body,
    const RuntimeWaterBuoyancySettings& settings,
    const RuntimeRealityMatrixFrame& reality,
    world::GlobalPosition domain_origin,
    float delta_seconds
);

} // namespace vice::runtime
