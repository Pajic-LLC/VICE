#pragma once

#include <vice/runtime/water_buoyancy.hpp>

#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)
#include <vice/rigid_body/rigid_body.hpp>
#endif

namespace vice::runtime {

#if defined(VICE_RUNTIME_AUTHORED_PHYSICS)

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

#endif // VICE_RUNTIME_AUTHORED_PHYSICS

} // namespace vice::runtime
