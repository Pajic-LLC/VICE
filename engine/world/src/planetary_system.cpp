#include <vice/world/planetary_system.hpp>

#include <cmath>
#include <unordered_map>
#include <utility>

namespace vice::world {
namespace {

[[nodiscard]] bool is_finite_position(const GlobalPosition value) noexcept {
    return std::isfinite(value.x) &&
        std::isfinite(value.y) &&
        std::isfinite(value.z);
}

[[nodiscard]] bool is_finite_vector(const GlobalVector value) noexcept {
    return std::isfinite(value.x) &&
        std::isfinite(value.y) &&
        std::isfinite(value.z);
}

[[nodiscard]] GlobalPosition add(
    const GlobalPosition position,
    const GlobalVector offset
) noexcept {
    return {
        position.x + offset.x,
        position.y + offset.y,
        position.z + offset.z,
    };
}

[[nodiscard]] GlobalVector add(
    const GlobalVector left,
    const GlobalVector right
) noexcept {
    return {
        left.x + right.x,
        left.y + right.y,
        left.z + right.z,
    };
}

} // namespace

const PlanetarySystemBodyState* PlanetarySystemFrame::find(
    const PersistentId id
) const noexcept {
    for (const auto& state : bodies) {
        if (state.body.id == id) return &state;
    }
    return nullptr;
}

PlanetarySystemFrame evaluate_planetary_system(
    const std::span<const PlanetarySystemBodyDesc> descriptions,
    const double unix_time_seconds
) {
    PlanetarySystemFrame result;
    if (descriptions.empty()) {
        result.diagnostics = "Planetary system has no bodies.";
        return result;
    }
    if (descriptions.size() > 100'000U) {
        result.diagnostics = "Planetary system exceeds the 100000-body evaluation limit.";
        return result;
    }
    if (!std::isfinite(unix_time_seconds) ||
        std::abs(unix_time_seconds) > 1.0e15) {
        result.diagnostics = "Planetary system simulation time is outside the supported range.";
        return result;
    }

    std::unordered_map<PersistentId, std::size_t, PersistentIdHash> indices;
    indices.reserve(descriptions.size());
    for (std::size_t index = 0U; index < descriptions.size(); ++index) {
        const auto& description = descriptions[index];
        if (!planetary_body_desc_valid(description.body)) {
            result.diagnostics = "Planetary system contains an invalid body descriptor.";
            return result;
        }
        if (!indices.emplace(description.body.id, index).second) {
            result.diagnostics = "Planetary system contains duplicate persistent body IDs.";
            return result;
        }
        if (description.parent_id.has_value() != description.orbit.has_value()) {
            result.diagnostics = "Every planetary child must define both a parent ID and orbit elements.";
            return result;
        }
        if (!description.parent_id.has_value() &&
            description.orbit.has_value()) {
            result.diagnostics = "A root planetary body cannot define parent-relative orbit elements.";
            return result;
        }
    }

    result.bodies.resize(descriptions.size());
    // 0 = unresolved, 1 = resolving, 2 = resolved.
    std::vector<std::uint8_t> marks(descriptions.size(), 0U);
    std::vector<std::uint16_t> hierarchy_depth(descriptions.size(), 0U);
    std::string failure;
    const auto resolve = [&](const auto& self, const std::size_t index, const std::size_t depth) -> bool {
        if (depth > 256U) {
            failure = "Planetary system hierarchy exceeds the 256-level nesting limit.";
            return false;
        }
        if (marks[index] == 2U) return true;
        if (marks[index] == 1U) {
            failure = "Planetary system parent relationships contain a cycle.";
            return false;
        }
        marks[index] = 1U;

        const auto& description = descriptions[index];
        PlanetaryBodyDesc body = description.body;
        GlobalVector velocity{};

        if (description.parent_id.has_value()) {
            const auto parent_iterator = indices.find(*description.parent_id);
            if (parent_iterator == indices.end()) {
                failure = "Planetary system references a parent persistent ID that does not exist.";
                return false;
            }
            const std::size_t parent_index = parent_iterator->second;
            if (parent_index == index) {
                failure = "A planetary body cannot orbit itself.";
                return false;
            }
            if (!self(self, parent_index, depth + 1U)) return false;

            if (hierarchy_depth[parent_index] >= 256U) {
                failure = "Planetary system hierarchy exceeds the 256-level nesting limit.";
                return false;
            }
            hierarchy_depth[index] = static_cast<std::uint16_t>(
                hierarchy_depth[parent_index] + 1U
            );
            const auto& parent_state = result.bodies[parent_index];
            const auto orbit = evaluate_planetary_orbit(
                *description.orbit,
                parent_state.body.gravitational_parameter_m3_s2,
                unix_time_seconds
            );
            if (!orbit.has_value()) {
                failure = "Planetary system could not evaluate a child's elliptic orbit.";
                return false;
            }
            body.center = add(
                parent_state.body.center,
                orbit->relative_position_m
            );
            velocity = add(
                parent_state.global_velocity_m_s,
                orbit->relative_velocity_m_s
            );
            if (!is_finite_position(body.center) || !is_finite_vector(velocity)) {
                failure = "Planetary system propagation produced a non-finite global state.";
                return false;
            }
        }

        const auto pose = evaluate_planetary_body_pose(body, unix_time_seconds);
        if (!pose.has_value()) {
            failure = "Planetary system could not evaluate a body's rotational pose.";
            return false;
        }
        result.bodies[index] = PlanetarySystemBodyState{
            .body = std::move(body),
            .pose = *pose,
            .global_velocity_m_s = velocity,
        };
        marks[index] = 2U;
        return true;
    };

    for (std::size_t index = 0U; index < descriptions.size(); ++index) {
        if (!resolve(resolve, index, 0U)) {
            result.bodies.clear();
            result.diagnostics = failure.empty()
                ? "Planetary system could not resolve its hierarchy."
                : std::move(failure);
            return result;
        }
    }
    return result;
}

PlanetarySystemFrame evaluate_planetary_system(
    const std::span<const PlanetarySystemBodyDesc> descriptions,
    const WorldClock& clock,
    const double simulation_epoch_unix_seconds
) {
    if (!valid(clock) || !std::isfinite(simulation_epoch_unix_seconds) ||
        std::abs(simulation_epoch_unix_seconds) > 1.0e15) {
        PlanetarySystemFrame result;
        result.diagnostics = "Planetary system requires a valid WorldClock and explicit simulation epoch.";
        return result;
    }
    const double simulation_seconds =
        static_cast<double>(clock.ticks) /
        static_cast<double>(world_ticks_per_second);
    const double unix_time_seconds =
        simulation_epoch_unix_seconds + simulation_seconds;
    return evaluate_planetary_system(descriptions, unix_time_seconds);
}

} // namespace vice::world
