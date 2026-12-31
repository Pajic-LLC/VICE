#pragma once

#include <vice/project/project.hpp>
#include <vice/runtime/scene.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace vice::runtime {

// The benchmark project opts into the normal PlanetaryTerrainWorld controller
// by using its stable game target. Other projects do not allocate terrain or
// change their weather state.
[[nodiscard]] bool is_planetary_terrain_benchmark_project(
    const project::Manifest& manifest
) noexcept;

class PlanetaryTerrainBenchmarkScene final {
public:
    PlanetaryTerrainBenchmarkScene();
    ~PlanetaryTerrainBenchmarkScene();

    PlanetaryTerrainBenchmarkScene(const PlanetaryTerrainBenchmarkScene&) = delete;
    PlanetaryTerrainBenchmarkScene& operator=(const PlanetaryTerrainBenchmarkScene&) = delete;
    PlanetaryTerrainBenchmarkScene(PlanetaryTerrainBenchmarkScene&&) = delete;
    PlanetaryTerrainBenchmarkScene& operator=(PlanetaryTerrainBenchmarkScene&&) = delete;

    [[nodiscard]] bool initialize(
        render::Device& device,
        RuntimeSceneRenderer& renderer,
        std::string* diagnostics = nullptr
    );

    // Refresh streaming and submit the current spherical terrain cover before
    // the scene renderer records its frame. The WorldClock is never replaced
    // or advanced by this benchmark adapter.
    [[nodiscard]] bool update(
        const world::World& world,
        std::uint32_t viewport_height_pixels,
        std::string* diagnostics = nullptr
    );

    void shutdown() noexcept;
    [[nodiscard]] bool active() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vice::runtime
