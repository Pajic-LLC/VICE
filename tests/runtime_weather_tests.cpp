#include <vice/runtime/weather.hpp>
#include <vice/runtime/visual_quality.hpp>

#include <algorithm>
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

    // Integrated wind: a constant wind matches time * velocity from the seed.
    {
        RuntimeWeatherWindIntegrator integrator{};
        RuntimeWeatherTransition steady{
            .from = partly, .to = partly, .start_ticks = 0U,
            .duration_ticks = 0U, .enabled = false,
        };
        const auto& layer = partly.layers[2];
        auto frame = make_runtime_weather_frame(steady, vice::world::WorldClock{10'000'000U});
        runtime_weather_integrate_wind(integrator, frame, RuntimeCloudWeatherSettings{}, 10'000'000U);
        assert(std::abs(frame.layers[2].wind_offset_x_m - 10.0F * layer.wind_x_m_s) < 1.0e-3F);

        // Reverse the wind abruptly. The offset must keep moving from where it
        // was, never jump to time * new velocity.
        RuntimeWeatherState reversed = partly;
        for (auto& item : reversed.layers) {
            item.wind_x_m_s = -item.wind_x_m_s;
            item.wind_z_m_s = -item.wind_z_m_s;
        }
        steady.to = reversed;
        const float before_change = frame.layers[2].wind_offset_x_m;
        auto changed = make_runtime_weather_frame(steady, vice::world::WorldClock{11'000'000U});
        runtime_weather_integrate_wind(integrator, changed, RuntimeCloudWeatherSettings{}, 11'000'000U);
        const float expected = before_change + 0.5F * (layer.wind_x_m_s - layer.wind_x_m_s);
        assert(std::abs(changed.layers[2].wind_offset_x_m - expected) < 1.0e-3F);
        auto later = make_runtime_weather_frame(steady, vice::world::WorldClock{12'000'000U});
        runtime_weather_integrate_wind(integrator, later, RuntimeCloudWeatherSettings{}, 12'000'000U);
        assert(std::abs(later.layers[2].wind_offset_x_m - (before_change - layer.wind_x_m_s)) < 1.0e-3F);
        // time * current velocity would have produced a large negative offset.
        assert(later.layers[2].wind_offset_x_m > 0.0F || layer.wind_x_m_s <= 0.0F);

        // A backward clock jump reseeds from the clock.
        auto rewound = make_runtime_weather_frame(steady, vice::world::WorldClock{2'000'000U});
        runtime_weather_integrate_wind(integrator, rewound, RuntimeCloudWeatherSettings{}, 2'000'000U);
        assert(std::abs(rewound.layers[2].wind_offset_x_m - 2.0F * -layer.wind_x_m_s) < 1.0e-3F);

        // Determinism: the same tick sequence gives the same offsets.
        RuntimeWeatherWindIntegrator again{};
        auto repeat = make_runtime_weather_frame(steady, vice::world::WorldClock{2'000'000U});
        runtime_weather_integrate_wind(again, repeat, RuntimeCloudWeatherSettings{}, 2'000'000U);
        assert(repeat.layers[2].wind_offset_x_m == rewound.layers[2].wind_offset_x_m);
    }

    // Sample offsets are negated so shaders that add them move clouds with the wind.
    assert(std::abs(runtime_cloud_sample_offset_m(100.0, 1'000.0) - 900.0F) < 1.0e-3F);
    assert(std::abs(runtime_cloud_sample_offset_m(-100.0, 1'000.0) - 100.0F) < 1.0e-3F);
    {
        RuntimeCloudWeatherSettings windy{};
        windy.wind_speed_m_s = 10.0F;
        windy.wind_direction_x = 1.0F;
        windy.wind_direction_z = 0.0F;
        windy.feature_size_m = 1'000.0F;
        const double integrated[2] = {100.0, 0.0};
        const auto analytic = make_runtime_cloud_shadow_frame(
            vice::world::WorldClock{0U}, 1.0F, windy, true, integrated
        );
        // Cloud at world x is sampled at x + offset. After the wind carries it
        // to x + 100, the sample must land where the cloud started.
        const float sample = 100.0F + analytic.wind_offset_x_m;
        assert(std::abs(sample) < 1.0e-3F || std::abs(sample - 32'000.0F) < 1.0e-3F);
    }

    // Planet frame: altitude is radial from the body centre, flat fallback uses Y.
    {
        const auto planet = runtime_weather_planet_frame(
            true, 0.0, 0.0, 0.0, 6'371'000.0, 6'372'000.0, 0.0, 0.0
        );
        assert(planet.spherical);
        assert(std::abs(planet.camera_altitude_m - 1'000.0) < 1.0e-6);
        assert(std::abs(planet.center_from_camera_x + 6'372'000.0) < 1.0e-6);
        const auto flat = runtime_weather_planet_frame(
            false, 0.0, 0.0, 0.0, 0.0, 0.0, 250.0, 0.0
        );
        assert(!flat.spherical);
        assert(std::abs(flat.camera_altitude_m - 250.0) < 1.0e-6);
    }

    {
        auto jumped = partly;
        jumped.layers[2].coverage = std::min(1.0F, partly.layers[2].coverage + 0.5F);
        assert(runtime_weather_state_jumped(partly, jumped));
        assert(!runtime_weather_state_jumped(partly, partly));
    }

    // Visible cloud detection gates volumetric cloud work on clear skies.
    {
        assert(!runtime_weather_has_visible_clouds(clear));
        assert(runtime_weather_has_visible_clouds(partly));
        assert(runtime_weather_has_visible_clouds(overcast));
        auto zero_density = overcast;
        for (auto& layer : zero_density.layers) layer.density = 0.0F;
        assert(!runtime_weather_has_visible_clouds(zero_density));
        auto inverted = clear;
        inverted.layers[0].coverage = 0.8F;
        inverted.layers[0].density = 0.8F;
        inverted.layers[0].base_altitude_m = 2'000.0F;
        inverted.layers[0].top_altitude_m = 1'000.0F;
        assert(!runtime_weather_has_visible_clouds(inverted));
    }

    return 0;
}
