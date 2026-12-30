#include <vice/runtime/weather.hpp>
#include <vice/runtime/visual_quality.hpp>

#include <cassert>
#include <cmath>
#include <cstdint>
#include <initializer_list>

int main() {
    using namespace vice::runtime;

    const auto clear = runtime_weather_preset(RuntimeWeatherPreset::clear);
    const auto partly = runtime_weather_preset(RuntimeWeatherPreset::partly_cloudy);
    const auto overcast = runtime_weather_preset(RuntimeWeatherPreset::overcast);
    const auto storm = runtime_weather_preset(RuntimeWeatherPreset::storm);
    const auto doomsday = runtime_weather_preset(RuntimeWeatherPreset::doomsday);
    for (const auto* preset : {&clear, &partly, &overcast, &storm, &doomsday}) {
        assert(runtime_weather_state_valid(*preset));
    }
    assert(clear.precipitation_mm_h == 0.0F);
    assert(clear.layers[0].coverage == 0.0F);
    assert(partly.layers[2].coverage > 0.0F);
    assert(overcast.layers[0].coverage > 0.9F);
    assert(storm.precipitation_mm_h > 0.0F);
    assert(doomsday.turbidity == 1.0F);
    assert(doomsday.layers[3].coverage == 1.0F);

    RuntimeWeatherTransition transition{
        .from = clear,
        .to = storm,
        .start_ticks = 10'000U,
        .duration_ticks = 20'000U,
        .enabled = true,
    };
    const auto before = runtime_weather_transition_state(transition, 9'999U);
    const auto middle_a = runtime_weather_transition_state(transition, 20'000U);
    const auto middle_b = runtime_weather_transition_state(transition, 20'000U);
    const auto after = runtime_weather_transition_state(transition, 30'000U);
    assert(before.precipitation_mm_h == 0.0F);
    assert(middle_a.precipitation_mm_h > 0.0F);
    assert(middle_a.precipitation_mm_h == middle_b.precipitation_mm_h);
    assert(middle_a.layers[3].density == middle_b.layers[3].density);
    assert(after.precipitation_mm_h == storm.precipitation_mm_h);

    const vice::world::WorldClock clock_a{20'000U};
    const vice::world::WorldClock clock_b{20'000U};
    const auto frame_a = make_runtime_weather_frame(transition, clock_a);
    const auto frame_b = make_runtime_weather_frame(transition, clock_b);
    assert(frame_a.layers[3].wind_offset_x_m == frame_b.layers[3].wind_offset_x_m);
    assert(frame_a.layers[3].wind_offset_z_m == frame_b.layers[3].wind_offset_z_m);
    assert(frame_a.direct_sun_transmittance == frame_b.direct_sun_transmittance);

    RuntimeWeatherState completely_clear = clear;
    for (auto& layer : completely_clear.layers) {
        layer.coverage = 0.0F;
        layer.density = 1.0F;
    }
    RuntimeWeatherState full_coverage = clear;
    for (auto& layer : full_coverage.layers) {
        layer.coverage = 1.0F;
        layer.density = 1.0F;
    }
    assert(runtime_weather_sun_transmittance(completely_clear) == 1.0F);
    assert(runtime_weather_sun_transmittance(full_coverage) < 0.001F);
    assert(runtime_weather_sun_transmittance(doomsday) < 0.001F);
    assert(runtime_weather_sky_ambient_factor(doomsday) < 0.3F);
    assert(runtime_weather_state_valid(runtime_weather_state_from_cloud_settings(
        RuntimeCloudWeatherSettings{}
    )));

    const auto low = runtime_volumetric_cloud_quality_settings(RenderQualityTier::low);
    const auto medium = runtime_volumetric_cloud_quality_settings(RenderQualityTier::medium);
    const auto high = runtime_volumetric_cloud_quality_settings(RenderQualityTier::high);
    const auto ultra = runtime_volumetric_cloud_quality_settings(RenderQualityTier::ultra);
    assert(!low.raymarch);
    assert(medium.raymarch && medium.resolution_scale == 4U && medium.view_steps == 12U && medium.light_steps == 2U);
    assert(high.resolution_scale == 2U && high.view_steps > medium.view_steps);
    assert(ultra.resolution_scale == 1U && ultra.view_steps > high.view_steps);
    assert(medium.depth_aware_upsample && high.depth_aware_upsample && ultra.depth_aware_upsample);
    const auto low_visual = runtime_visual_quality_settings(RenderQualityTier::low);
    const auto automatic_visual = runtime_visual_quality_settings(RenderQualityTier::automatic);
    const auto medium_visual = runtime_visual_quality_settings(RenderQualityTier::medium);
    const auto high_visual = runtime_visual_quality_settings(RenderQualityTier::high);
    const auto ultra_visual = runtime_visual_quality_settings(RenderQualityTier::ultra);
    assert(!low_visual.volumetric_clouds);
    assert(automatic_visual.volumetric_clouds &&
        automatic_visual.cloud_resolution_scale == medium_visual.cloud_resolution_scale);
    assert(medium_visual.volumetric_clouds && medium_visual.cloud_resolution_scale == 4U);
    assert(high_visual.volumetric_clouds && high_visual.cloud_resolution_scale == 2U);
    assert(ultra_visual.volumetric_clouds && ultra_visual.cloud_resolution_scale == 1U);

    assert(runtime_weather_ring_slot_matches(0U, 0U));
    assert(runtime_weather_ring_slot_matches(1U, 1U));
    assert(runtime_weather_ring_slot_matches(2U, 2U));
    assert(runtime_weather_ring_slot_matches(3U, 0U));
    assert(!runtime_weather_ring_slot_matches(3U, 1U));

    RuntimeWeatherHistorySignature old_signature{
        .width = 1'920U, .height = 1'080U, .resolution_scale = 4U,
        .camera_x = 0.0, .camera_y = 0.0, .camera_z = 0.0,
        .forward_x = 0.0F, .forward_y = 0.0F, .forward_z = -1.0F, .valid = true,
    };
    auto next_signature = old_signature;
    assert(!runtime_weather_history_requires_reset(old_signature, next_signature));
    next_signature.width = 1'280U;
    assert(runtime_weather_history_requires_reset(old_signature, next_signature));
    next_signature = old_signature;
    next_signature.camera_x = 300.0;
    assert(runtime_weather_history_requires_reset(old_signature, next_signature));
    next_signature = old_signature;
    next_signature.resolution_scale = 2U;
    assert(runtime_weather_history_requires_reset(old_signature, next_signature));
    next_signature = old_signature;
    next_signature.forward_x = 1.0F;
    next_signature.forward_z = 0.0F;
    assert(runtime_weather_history_requires_reset(old_signature, next_signature));
    assert(runtime_weather_history_requires_reset(old_signature, old_signature, true));

    RuntimeWeatherState invalid = clear;
    invalid.layers[0].top_altitude_m = invalid.layers[0].base_altitude_m;
    assert(!runtime_weather_state_valid(invalid));

    RuntimeWeatherState externally_authored{};
    externally_authored.layers[0].type = RuntimeCloudType::cirrus;
    assert(runtime_weather_state_valid(externally_authored));
    const auto type_transition = runtime_weather_interpolate(
        externally_authored, clear, 0.75F
    );
    assert(type_transition.layers[0].type == RuntimeCloudType::stratus);

    return 0;
}
