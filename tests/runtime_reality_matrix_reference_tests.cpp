#include <vice/runtime/reality_matrix.hpp>

#include <cmath>
#include <iostream>

#define CHECK(c) do { if (!(c)) { std::cerr << "reality_matrix_reference_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

namespace {

vice::runtime::RuntimeRealityMatrixFrame evaluate_at(
    const double epoch,
    const double latitude,
    const double longitude
) {
    vice::runtime::RuntimeRealityMatrixInput input{};
    input.astronomy.epoch_unix_seconds = epoch;
    input.astronomy.observer_latitude_degrees = latitude;
    input.astronomy.observer_longitude_degrees = longitude;
    input.weather.seed = 0x5245414C495459ULL;
    input.clock.ticks = 0U;
    return vice::runtime::evaluate_runtime_reality_matrix(input);
}

} // namespace

int main() {
    // Miami near summer-solstice local solar noon: Sun should be very high.
    const auto miami_noon = evaluate_at(1'750'525'200.0, 25.7617, -80.1918);
    CHECK(miami_noon.valid);
    CHECK(miami_noon.celestial.sun_altitude_radians > 1.25F);
    CHECK(miami_noon.night_environment.astronomical_night_factor < 0.05F);
    CHECK(miami_noon.surface.astronomical_tide_height_m >= -0.53F);
    CHECK(miami_noon.surface.astronomical_tide_height_m <= 0.53F);

    // Miami civil midnight includes the daylight-saving and longitude offset;
    // the Sun should still be safely below the horizon.
    const auto miami_midnight = evaluate_at(1'750'564'800.0, 25.7617, -80.1918);
    CHECK(miami_midnight.valid);
    CHECK(miami_midnight.celestial.sun_altitude_radians < -0.63F);
    CHECK(miami_midnight.night_environment.astronomical_night_factor > 0.95F);

    // London at the December solstice: low winter-noon Sun, not tropical noon.
    const auto london_winter_noon = evaluate_at(1'766'318'400.0, 51.5072, -0.1276);
    CHECK(london_winter_noon.valid);
    CHECK(london_winter_noon.celestial.sun_altitude_radians > 0.15F);
    CHECK(london_winter_noon.celestial.sun_altitude_radians < 0.55F);
    CHECK(london_winter_noon.night_environment.astronomical_night_factor < 0.05F);

    const auto repeat = evaluate_at(1'750'564'800.0, 25.7617, -80.1918);
    CHECK(repeat.valid);
    CHECK(repeat.celestial.sun_direction.x == miami_midnight.celestial.sun_direction.x);
    CHECK(repeat.celestial.sun_direction.y == miami_midnight.celestial.sun_direction.y);
    CHECK(repeat.celestial.moon_direction.z == miami_midnight.celestial.moon_direction.z);
    CHECK(std::isfinite(repeat.atmosphere.turbidity));
    CHECK(repeat.atmosphere.turbidity == miami_midnight.atmosphere.turbidity);

    return 0;
}
