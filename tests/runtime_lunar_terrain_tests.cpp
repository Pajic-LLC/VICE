#include <vice/runtime/lunar_terrain.hpp>

#include <cmath>
#include <iostream>
#include <limits>

#define CHECK(c) do { if (!(c)) { std::cerr << "lunar_terrain_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice::runtime;

    const auto lunar_material = runtime_lunar_terrain_material();
    CHECK(lunar_material.roughness > 0.9F);
    CHECK(lunar_material.base_color.x > 0.35F && lunar_material.base_color.x < 0.5F);

    const vice::world::PlanetaryQuaternion identity{};
    const auto up_global = runtime_local_eus_direction_to_global(
        {0.0F, 1.0F, 0.0F}, 0.0, 0.0, identity
    );
    CHECK(std::abs(up_global.x - 1.0F) < 1.0e-5F);
    CHECK(std::abs(up_global.y) < 1.0e-5F);
    CHECK(std::abs(up_global.z) < 1.0e-5F);
    const auto east_global = runtime_local_eus_direction_to_global(
        {1.0F, 0.0F, 0.0F}, 0.0, 0.0, identity
    );
    CHECK(std::abs(east_global.z + 1.0F) < 1.0e-5F);
    const auto lunar_orientation = runtime_lunar_body_orientation_to_global(
        {0.0F, 1.0F, 0.0F},
        {0.0F, 0.0F, -1.0F},
        {-1.0F, 0.0F, 0.0F},
        0.0, 0.0, identity
    );
    CHECK(lunar_orientation.has_value());
    CHECK(std::abs(lunar_orientation->x) < 1.0e-5);
    CHECK(std::abs(lunar_orientation->y) < 1.0e-5);
    CHECK(std::abs(lunar_orientation->z) < 1.0e-5);
    CHECK(std::abs(lunar_orientation->w - 1.0) < 1.0e-5);
    CHECK(!runtime_lunar_body_orientation_to_global(
        {0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F},
        0.0, 0.0, identity
    ).has_value());

    const double serenitatis = runtime_lunar_terrain_elevation_m(28.0, 17.0);
    const double highlands = runtime_lunar_terrain_elevation_m(-45.0, 130.0);
    CHECK(std::isfinite(serenitatis));
    CHECK(std::isfinite(highlands));
    CHECK(serenitatis < highlands - 1'500.0);
    CHECK(serenitatis == runtime_lunar_terrain_elevation_m(28.0, 17.0));

    for (double latitude = -90.0; latitude <= 90.0; latitude += 15.0) {
        for (double longitude = -180.0; longitude < 180.0; longitude += 30.0) {
            const double elevation = runtime_lunar_terrain_elevation_m(latitude, longitude);
            CHECK(std::isfinite(elevation));
            CHECK(elevation >= -9'000.0 && elevation <= 12'000.0);
        }
    }

    CHECK(runtime_lunar_terrain_elevation_m(
        std::numeric_limits<double>::quiet_NaN(), 0.0
    ) == 0.0);
    CHECK(runtime_lunar_terrain_elevation_m(91.0, 0.0) == 0.0);

    return 0;
}
