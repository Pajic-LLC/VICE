#include <vice/runtime/sun_shadow.hpp>

#include <cassert>
#include <cmath>
#include <cstdint>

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
    assert(medium.filter_samples == 6U);
    assert(high.filter_samples > medium.filter_samples);
    assert(ultra.filter_samples > high.filter_samples);
    assert(ultra.maximum_penumbra_radius_texels > high.maximum_penumbra_radius_texels);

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

    const world::WorldClock epoch{0U};
    const world::WorldClock later{world::world_ticks_per_second * 60U};
    const auto cloud_a = make_runtime_cloud_shadow_frame(epoch, 1.0F);
    const auto cloud_b = make_runtime_cloud_shadow_frame(epoch, 1.0F);
    const auto cloud_later = make_runtime_cloud_shadow_frame(later, 1.0F);
    assert(cloud_a.wind_offset_x_m == cloud_b.wind_offset_x_m);
    assert(cloud_a.wind_offset_z_m == cloud_b.wind_offset_z_m);
    assert(cloud_a.fade == cloud_b.fade);
    assert(cloud_later.wind_offset_x_m != cloud_a.wind_offset_x_m);
    assert(cloud_later.wind_offset_z_m != cloud_a.wind_offset_z_m);
    assert(cloud_a.fade == cloud_a.coverage);
    assert(make_runtime_cloud_shadow_frame(epoch, 0.0F).fade == 0.0F);
    assert(make_runtime_cloud_shadow_frame(epoch, 0.5F).fade <
        make_runtime_cloud_shadow_frame(epoch, 1.0F).fade);
    assert(make_runtime_cloud_shadow_frame(epoch, 1.0F, 2.0F).coverage == 1.0F);
    assert(make_runtime_cloud_shadow_frame(epoch, 1.0F, -1.0F).coverage == 0.0F);

    for (std::uint64_t frame = 0U; frame < 256U; ++frame) {
        const auto expected = vice::render::frame_upload_slot_for_index(frame);
        assert(runtime_sun_shadow_ring_slot_matches(frame, expected));
        assert(!runtime_sun_shadow_ring_slot_matches(
            frame, (expected + 1U) % vice::render::max_frames_in_flight
        ));
    }
    assert(!runtime_sun_shadow_ring_slot_matches(
        10U, vice::render::max_frames_in_flight
    ));

    return 0;
}
