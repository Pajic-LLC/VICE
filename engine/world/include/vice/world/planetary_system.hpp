#pragma once

#include <vice/world/planetary_orbit.hpp>

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vice::world {

// A root has neither parent_id nor orbit and uses body.center as its inertial
// anchor. A child has both and derives its global centre from its parent's
// evaluated centre plus its elliptic orbit. The parent's gravitational
// parameter is used for the child's two-body propagation.
struct PlanetarySystemBodyDesc {
    PlanetaryBodyDesc body{};
    std::optional<PersistentId> parent_id;
    std::optional<PlanetaryOrbitElements> orbit;
};

struct PlanetarySystemBodyState {
    PlanetaryBodyDesc body{};
    PlanetaryBodyPose pose{};
    GlobalVector global_velocity_m_s{};
};

struct PlanetarySystemFrame {
    std::vector<PlanetarySystemBodyState> bodies;
    std::string diagnostics;

    [[nodiscard]] explicit operator bool() const noexcept {
        return diagnostics.empty() && !bodies.empty();
    }

    [[nodiscard]] const PlanetarySystemBodyState* find(
        PersistentId id
    ) const noexcept;
};

// Evaluates a hierarchy of root anchors, planets, moons or other elliptic
// satellites. Input may be in any order; output preserves input order.
// Cycles, duplicate IDs, missing parents, and incomplete parent/orbit pairs
// are rejected. Multiple independent inertial roots are supported.
[[nodiscard]] PlanetarySystemFrame evaluate_planetary_system(
    std::span<const PlanetarySystemBodyDesc> bodies,
    double unix_time_seconds
);

// Simulation-time overload. No wall clock is sampled.
[[nodiscard]] PlanetarySystemFrame evaluate_planetary_system(
    std::span<const PlanetarySystemBodyDesc> bodies,
    const WorldClock& clock,
    double simulation_epoch_unix_seconds
);

} // namespace vice::world
