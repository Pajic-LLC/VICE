#include <vice/runtime/weather.hpp>

#include <cassert>
#include <cmath>
#include <limits>

int main() {
    using namespace vice::runtime;

    RuntimeWeatherFrame clear{};
    clear.state = runtime_weather_preset(RuntimeWeatherPreset::clear);
    clear.direct_sun_transmittance = 1.0F;
    const auto clear_optics = evaluate_runtime_atmospheric_optics(clear);
    assert(clear_optics.liquid_precipitation == 0.0F);
    assert(clear_optics.ice_crystal_coverage == 0.0F);
    assert(clear_optics.solar_visibility == 1.0F);

    RuntimeWeatherFrame storm{};
    storm.state = runtime_weather_preset(RuntimeWeatherPreset::storm);
    storm.direct_sun_transmittance = runtime_weather_sun_transmittance(storm.state);
    const auto storm_optics = evaluate_runtime_atmospheric_optics(storm);
    assert(storm_optics.liquid_precipitation > 0.8F);
    assert(storm_optics.ice_crystal_coverage > 0.25F);
    assert(storm_optics.solar_visibility < 0.2F);

    RuntimeWeatherFrame cirrus{};
    cirrus.state.layers[0] = RuntimeWeatherLayer{
        .type = RuntimeCloudType::cirrus, .coverage = 0.8F, .density = 0.7F,
        .base_altitude_m = 8'000.0F, .top_altitude_m = 12'500.0F,
        .feature_size_m = 5'000.0F,
    };
    cirrus.direct_sun_transmittance = 0.95F;
    const auto cirrus_optics = evaluate_runtime_atmospheric_optics(cirrus);
    assert(cirrus_optics.liquid_precipitation == 0.0F);
    assert(cirrus_optics.ice_crystal_coverage > 0.4F);

    RuntimeWeatherFrame stratus{};
    stratus.state.layers[0] = RuntimeWeatherLayer{
        .type = RuntimeCloudType::stratus, .coverage = 0.8F, .density = 0.7F,
        .base_altitude_m = 400.0F, .top_altitude_m = 1'200.0F,
        .feature_size_m = 2'000.0F,
    };
    stratus.direct_sun_transmittance = 0.95F;
    const auto stratus_optics = evaluate_runtime_atmospheric_optics(stratus);
    assert(stratus_optics.ice_crystal_coverage == 0.0F);

    RuntimeWeatherFrame anvil{};
    anvil.state.layers[0] = RuntimeWeatherLayer{
        .type = RuntimeCloudType::cumulonimbus, .coverage = 0.9F, .density = 0.9F,
        .base_altitude_m = 700.0F, .top_altitude_m = 14'000.0F,
        .feature_size_m = 3'600.0F,
    };
    const auto anvil_optics = evaluate_runtime_atmospheric_optics(anvil);
    assert(anvil_optics.ice_crystal_coverage > 0.1F);
    anvil.state.layers[0].top_altitude_m = 4'500.0F;
    const auto shallow_storm_optics = evaluate_runtime_atmospheric_optics(anvil);
    assert(shallow_storm_optics.ice_crystal_coverage == 0.0F);

    RuntimeWeatherFrame invalid{};
    invalid.state.precipitation_mm_h = std::numeric_limits<float>::quiet_NaN();
    invalid.state.turbidity = std::numeric_limits<float>::infinity();
    invalid.direct_sun_transmittance = std::numeric_limits<float>::quiet_NaN();
    const auto invalid_a = evaluate_runtime_atmospheric_optics(invalid);
    const auto invalid_b = evaluate_runtime_atmospheric_optics(invalid);
    assert(invalid_a.liquid_precipitation == invalid_b.liquid_precipitation);
    assert(invalid_a.ice_crystal_coverage == invalid_b.ice_crystal_coverage);
    assert(invalid_a.aerosol_turbidity == 0.0F);
    assert(invalid_a.solar_visibility == 0.0F);
    assert(std::isfinite(invalid_a.liquid_precipitation));
    assert(std::isfinite(invalid_a.ice_crystal_coverage));
    assert(std::isfinite(invalid_a.aerosol_turbidity));

    return 0;
}
