#pragma once

#include <vice/runtime/celestial_lod.hpp>
#include <vice/runtime/planetary_terrain_world.hpp>

#include <memory>
#include <string>

namespace vice::runtime {

struct RuntimeLunarTerrainControllerSettings {
    PlanetaryTerrainWorldSettings terrain{};
    RuntimeCelestialBodyLodSettings lod{};
};

struct RuntimeLunarTerrainFrameInput {
    world::WorldClock clock{};
    world::GlobalPosition observer_global{};
    // Ephemeris direction transformed into the engine's global frame.
    math::Vec3 moon_direction_global{0.0F, 1.0F, 0.0F};
    // Moon body-local axes transformed into the engine's global frame.
    world::PlanetaryQuaternion moon_orientation_global{};
    double moon_distance_km = 384'400.0;
    std::uint32_t viewport_height_pixels = 1080U;
    float vertical_fov_radians = 1.04719755F;
    std::uint64_t frame_index = 0U;
};

struct RuntimeLunarTerrainFrameResult {
    bool valid = false;
    bool terrain_active = false;
    RuntimeCelestialBodyLodFrame lod{};
    PlanetaryTerrainWorldFrameResult terrain{};
    std::string diagnostics;
};

[[nodiscard]] PlanetaryTerrainMaterial runtime_lunar_terrain_material() noexcept;

// Procedural lunar elevation is deterministic and safe for worker-thread use.
// Replace the build callback with a versioned LOLA DEM sampler when a real
// lunar elevation asset is shipped with game content.
[[nodiscard]] double runtime_lunar_terrain_elevation_m(
    double latitude_degrees,
    double longitude_degrees
) noexcept;

class RuntimeLunarTerrainController final {
public:
    RuntimeLunarTerrainController(
        jobs::Scheduler& scheduler,
        render::Device& device,
        RuntimeLunarTerrainControllerSettings settings = {}
    );
    ~RuntimeLunarTerrainController();

    RuntimeLunarTerrainController(const RuntimeLunarTerrainController&) = delete;
    RuntimeLunarTerrainController& operator=(const RuntimeLunarTerrainController&) = delete;
    RuntimeLunarTerrainController(RuntimeLunarTerrainController&&) = delete;
    RuntimeLunarTerrainController& operator=(RuntimeLunarTerrainController&&) = delete;

    [[nodiscard]] bool valid() const noexcept;

    // Switches automatically between the far-field analytic Moon sphere and
    // the streamed planetary terrain world using the shared celestial LOD rule.
    [[nodiscard]] RuntimeLunarTerrainFrameResult update_and_submit(
        RuntimeSceneRenderer& scene,
        const RuntimeLunarTerrainFrameInput& input,
        PlanetaryTerrainMaterial material = runtime_lunar_terrain_material()
    );

    void clear_scene(RuntimeSceneRenderer& scene) noexcept;

private:
    RuntimeLunarTerrainControllerSettings settings_{};
    world::PlanetaryBodyDesc body_{};
    std::unique_ptr<PlanetaryTerrainWorld> terrain_world_{};
};

} // namespace vice::runtime
