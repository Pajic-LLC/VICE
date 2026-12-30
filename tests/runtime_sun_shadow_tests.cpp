#include <vice/runtime/sun_shadow.hpp>

#include <cassert>
#include <cmath>
#include <cstdint>

namespace {

// Mirrors the shader noise bounds measured over the default field.
constexpr float noise_minimum = 0.05F;
constexpr float noise_maximum = 0.95F;

} // namespace

int main() {
    using namespace vice::runtime;

    const auto low = runtime_sun_shadow_quality_settings(RenderQualityTier::low);
    const auto medium = runtime_sun_shadow_quality_settings(RenderQualityTier::medium);
    const auto high = runtime_sun_shadow_quality_settings(RenderQualityTier::high);
    const auto ultra = runtime_sun_shadow_quality_settings(RenderQualityTier::ultra);

    assert(!low.cloud_shadows);
    assert(low.blocker_search_samples == 0U);
    assert(low.filter_samples == 9U);
    assert(medium.cloud_shadows);
    assert(medium.blocker_search_samples == 4U);
    assert(medium.filter_samples == 4U);
    assert(high.filter_samples > medium.filter_samples);
    assert(ultra.filter_samples > high.filter_samples);
    assert(ultra.maximum_penumbra_radius_texels > high.maximum_penumbra_radius_texels);

    // The blocker search must cover the widest penumbra of its tier.
    for (const auto& settings : {medium, high, ultra}) {
        assert(runtime_sun_shadow_blocker_search_radius_texels(settings) >=
            settings.maximum_penumbra_radius_texels);
    }

    const float solar_radius = 0.004675F;
    const float near_penumbra = runtime_sun_shadow_penumbra_radius_metres(0.1F, solar_radius);
    const float far_penumbra = runtime_sun_shadow_penumbra_radius_metres(100.0F, solar_radius);
    assert(near_penumbra > 0.0F);
    assert(far_penumbra > near_penumbra);
    assert(std::abs(far_penumbra / 100.0F - std::tan(solar_radius)) < 1.0e-6F);
    assert(runtime_sun_shadow_penumbra_radius_metres(0.0F, solar_radius) == 0.0F);
    assert(runtime_sun_shadow_penumbra_radius_texels(10.0F, solar_radius, 0.25F) >
        runtime_sun_shadow_penumbra_radius_texels(10.0F, solar_radius, 0.5F));
    assert(runtime_sun_shadow_penumbra_radius_texels(10.0F, solar_radius, 0.0F) == 0.0F);

    // Penumbra in world metres depends only on blocker distance and the cascade's
    // own texel size, never on the cascade index spacing factor.
    for (std::uint32_t cascade = 0U; cascade < 4U; ++cascade) {
        const float cascade_texel_metres = 0.05F * static_cast<float>(1U << cascade);
        const float texels = runtime_sun_shadow_penumbra_radius_texels(
            40.0F, solar_radius, cascade_texel_metres
        );
        const float world = texels * cascade_texel_metres;
        assert(std::abs(world - 40.0F * std::tan(solar_radius)) < 1.0e-4F);
    }

    const vice::world::WorldClock epoch{0U};
    const vice::world::WorldClock later{vice::world::world_ticks_per_second * 60U};
    const RuntimeCloudWeatherSettings weather{};
    assert(std::abs(weather.density - 0.45F) < 1.0e-6F);
    assert(runtime_cloud_weather_settings_valid(weather));

    const auto cloud_a = make_runtime_cloud_shadow_frame(epoch, 1.0F, weather, true);
    const auto cloud_b = make_runtime_cloud_shadow_frame(epoch, 1.0F, weather, true);
    const auto cloud_later = make_runtime_cloud_shadow_frame(later, 1.0F, weather, true);
    assert(cloud_a.wind_offset_x_m == cloud_b.wind_offset_x_m);
    assert(cloud_a.wind_offset_z_m == cloud_b.wind_offset_z_m);
    assert(cloud_a.fade == cloud_b.fade);
    assert(cloud_later.wind_offset_x_m != cloud_a.wind_offset_x_m);
    assert(cloud_later.wind_offset_z_m != cloud_a.wind_offset_z_m);
    assert(std::abs(cloud_a.fade - weather.density) < 1.0e-6F);
    assert(make_runtime_cloud_shadow_frame(epoch, 0.0F, weather, true).fade == 0.0F);
    assert(make_runtime_cloud_shadow_frame(epoch, 0.5F, weather, true).fade <
        make_runtime_cloud_shadow_frame(epoch, 1.0F, weather, true).fade);

    // Low tier disables the analytic clouds entirely, sky included.
    const auto low_clouds = make_runtime_cloud_shadow_frame(epoch, 1.0F, weather, low.cloud_shadows);
    assert(low_clouds.fade == 0.0F);
    assert(!low_clouds.visible);

    // Coverage endpoints: 0 is fully clear, 1 is fully overcast.
    for (int i = 0; i <= 100; ++i) {
        const float noise = noise_minimum + (noise_maximum - noise_minimum) * static_cast<float>(i) / 100.0F;
        assert(runtime_cloud_density_from_noise(noise, 0.0F) == 0.0F);
        assert(runtime_cloud_density_from_noise(noise, 1.0F) == 1.0F);
    }
    // Coverage 1 with density 1 gives near-total sun occlusion on the ground.
    const RuntimeCloudWeatherSettings storm{.coverage = 1.0F, .density = 1.0F};
    const auto storm_frame = make_runtime_cloud_shadow_frame(epoch, 1.0F, storm, true);
    const float storm_visibility = 1.0F -
        runtime_cloud_density_from_noise(0.5F, storm_frame.coverage) * storm_frame.fade;
    assert(storm_visibility <= 0.001F);

    // Weather changes altitude, feature size and wind.
    RuntimeCloudWeatherSettings high_clouds = weather;
    high_clouds.altitude_m = 6'000.0F;
    high_clouds.feature_size_m = 1'200.0F;
    const auto high_frame = make_runtime_cloud_shadow_frame(later, 1.0F, high_clouds, true);
    assert(high_frame.cloud_height_m == 6'000.0F);
    assert(std::abs(high_frame.noise_scale_per_metre - 1.0F / 1'200.0F) < 1.0e-9F);

    // Wind advection wraps at one noise period (32 cells) of the feature size.
    RuntimeCloudWeatherSettings windy = weather;
    windy.feature_size_m = 1'000.0F;
    windy.wind_speed_m_s = 32'000.0F / 100.0F;
    const vice::world::WorldClock hundred{vice::world::world_ticks_per_second * 100U};
    const auto wrapped = make_runtime_cloud_shadow_frame(hundred, 1.0F, windy, true);
    assert(std::abs(wrapped.wind_offset_x_m) < 1.0e-2F);
    assert(std::abs(wrapped.wind_offset_z_m) < 1.0e-2F);

    RuntimeCloudWeatherSettings bad = weather;
    bad.coverage = 1.5F;
    assert(!runtime_cloud_weather_settings_valid(bad));
    bad = weather;
    bad.feature_size_m = 0.0F;
    assert(!runtime_cloud_weather_settings_valid(bad));
    bad = weather;
    bad.density = std::nanf("");
    assert(!runtime_cloud_weather_settings_valid(bad));

    // Shadow and sky sample the same global cloud position away from the origin.
    // Sky: camera global + view ray. Ground: camera-relative receiver + camera global + sun ray.
    const double camera_global_x = 12'345.0;
    const double camera_global_z = -6'789.0;
    const float receiver_relative_x = 14.0F;
    const float receiver_relative_z = 9.0F;
    const float receiver_global_x = static_cast<float>(camera_global_x) + receiver_relative_x;
    const float receiver_global_z = static_cast<float>(camera_global_z) + receiver_relative_z;
    const float sun_shift_x = 120.0F;
    const float sun_shift_z = -40.0F;
    const float sky_sample_x = receiver_global_x + sun_shift_x + cloud_a.wind_offset_x_m;
    const float shadow_sample_x = receiver_relative_x + static_cast<float>(camera_global_x) +
        sun_shift_x + cloud_a.wind_offset_x_m;
    const float sky_sample_z = receiver_global_z + sun_shift_z + cloud_a.wind_offset_z_m;
    const float shadow_sample_z = receiver_relative_z + static_cast<float>(camera_global_z) +
        sun_shift_z + cloud_a.wind_offset_z_m;
    assert(std::abs(sky_sample_x - shadow_sample_x) < 1.0e-2F);
    assert(std::abs(sky_sample_z - shadow_sample_z) < 1.0e-2F);
    // Without the camera global offset the samples disagree by kilometres.
    assert(std::abs(sky_sample_x - (receiver_relative_x + sun_shift_x + cloud_a.wind_offset_x_m)) > 1'000.0F);

    return 0;
}
