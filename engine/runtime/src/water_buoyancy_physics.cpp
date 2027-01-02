#include <vice/runtime/water_buoyancy_physics.hpp>

#include <cmath>

namespace vice::runtime {

RuntimeWaterBuoyancyResult apply_runtime_water_buoyancy(
    rigid_body::Domain& domain,
    const simulation::ParticipantId participant,
    const RuntimeWaterBuoyancyBodyDesc& body,
    const RuntimeWaterBuoyancySettings& settings,
    const RuntimeRealityMatrixFrame& reality,
    const world::GlobalPosition domain_origin,
    const float delta_seconds
) {
    RuntimeWaterBuoyancyResult result;
    const auto state = domain.body_state(participant);
    if (!state) {
        result.diagnostics = "Water buoyancy body is not present in the rigid-body Domain.";
        return result;
    }
    RuntimeWaterBuoyancyBodySnapshot snapshot;
    snapshot.world_position = {
        domain_origin.x + static_cast<double>(state->position.x),
        domain_origin.y + static_cast<double>(state->position.y),
        domain_origin.z + static_cast<double>(state->position.z),
    };
    snapshot.orientation = state->orientation;
    snapshot.linear_velocity_m_s = state->linear_velocity;
    snapshot.mass_kg = state->mass;
    result = evaluate_runtime_water_buoyancy(
        snapshot, body, settings, reality, domain_origin.y, delta_seconds
    );
    if (!result.valid || result.diagnostics.size() != 0U) return result;

    const math::Vec3 application_point_local{
        static_cast<float>(result.application_point_world.x - domain_origin.x),
        static_cast<float>(result.application_point_world.y - domain_origin.y),
        static_cast<float>(result.application_point_world.z - domain_origin.z),
    };
    const float impulse_squared = math::dot(
        result.impulse_newton_seconds, result.impulse_newton_seconds
    );
    if (std::isfinite(impulse_squared) && impulse_squared > 1.0e-12F) {
        if (!domain.apply_body_impulse(
                participant, result.impulse_newton_seconds, application_point_local
            )) {
            result.diagnostics = "Rigid-body Domain rejected the computed water buoyancy impulse.";
            return result;
        }
    }
    return result;
}

} // namespace vice::runtime
