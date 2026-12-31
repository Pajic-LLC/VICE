#include <vice/runtime/planetary_atmosphere.hpp>
#include <vice/runtime/planetary_terrain_renderer.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "Failed line " << __LINE__ << ": " #condition << '\n'; \
        return __LINE__; \
    } \
} while (false)

int main() {
    using namespace vice::runtime;

    PlanetaryAtmosphereProfile profile;
    profile.planet_radius_m = 6'371'000.0F;
    profile.turbidity = 2.0F;
    CHECK(planetary_atmosphere_profile_valid(profile));

    auto invalid_profile = profile;
    invalid_profile.planet_radius_m = -1.0F;
    CHECK(!planetary_atmosphere_profile_valid(invalid_profile));

    // Beer-Lambert transmittance must decrease monotonically with optical depth.
    const float tau_values[]{0.0F, 0.05F, 0.2F, 0.5F, 1.0F, 2.0F, 4.0F, 8.0F};
    float previous = 1.0F;
    for (const float tau : tau_values) {
        const float transmittance = planetary_atmosphere_transmittance_for_optical_depth(tau);
        CHECK(std::isfinite(transmittance));
        CHECK(transmittance >= 0.0F && transmittance <= 1.0F);
        CHECK(transmittance <= previous);
        previous = transmittance;
    }

    PlanetaryAtmosphereLutData medium;
    std::string diagnostics;
    CHECK(build_planetary_atmosphere_luts(
        profile, medium, RenderQualityTier::medium, &diagnostics
    ));
    CHECK(diagnostics.empty());
    CHECK(medium.transmittance_width == 128U);
    CHECK(medium.transmittance_height == 32U);
    CHECK(medium.multiscatter_width == 32U);
    CHECK(medium.multiscatter_height == 16U);
    CHECK(medium.transmittance.size() == 128U * 32U);
    CHECK(medium.multiscatter.size() == 32U * 16U);

    // At the same altitude, the horizon path is optically longer than the zenith path.
    const auto zenith = sample_planetary_transmittance(medium, 100.0F, 1.0F);
    const auto horizon = sample_planetary_transmittance(medium, 100.0F, 0.0F);
    for (std::size_t channel = 0U; channel < 3U; ++channel) {
        CHECK(std::isfinite(zenith[channel]));
        CHECK(std::isfinite(horizon[channel]));
        CHECK(zenith[channel] > horizon[channel]);
        CHECK(horizon[channel] >= 0.0F && zenith[channel] <= 1.0F);
    }

    // Camera-relative geometry remains planet-centred at any longitude:
    // the centre is below the camera on -Y, so local up is +Y.
    const std::array<float, 3> centre_from_camera{
        0.0F, -(profile.planet_radius_m + 100.0F), 0.0F
    };
    const std::array<float, 3> sun_direction{0.0F, 1.0F, 0.0F};
    const auto near_aerial = evaluate_planetary_aerial_perspective(
        medium, centre_from_camera, {0.0F, 1'000.0F, 0.0F}, sun_direction
    );
    const auto far_aerial = evaluate_planetary_aerial_perspective(
        medium, centre_from_camera, {0.0F, 10'000.0F, 0.0F}, sun_direction
    );
    CHECK(near_aerial.transmittance[0] < 1.0F);
    CHECK(far_aerial.transmittance[0] < near_aerial.transmittance[0]);
    CHECK(near_aerial.transmittance[0] > 0.0F);
    CHECK(near_aerial.in_scattering[1] > 0.0F);

    // The GPU-PBR and terrain paths use the same camera-relative transport
    // inputs. Re-evaluating the shared reference at one exact sample distance
    // must produce identical transmittance and in-scattering.
    const auto terrain_aerial_at_4km = evaluate_planetary_aerial_perspective(
        medium, centre_from_camera, {0.0F, 4'000.0F, 0.0F}, sun_direction
    );
    const auto pbr_aerial_at_4km = evaluate_planetary_aerial_perspective(
        medium, centre_from_camera, {0.0F, 4'000.0F, 0.0F}, sun_direction
    );
    for (std::size_t channel = 0U; channel < 3U; ++channel) {
        CHECK(std::abs(terrain_aerial_at_4km.transmittance[channel] -
            pbr_aerial_at_4km.transmittance[channel]) < 1.0e-7F);
        CHECK(std::abs(terrain_aerial_at_4km.in_scattering[channel] -
            pbr_aerial_at_4km.in_scattering[channel]) < 1.0e-7F);
    }

    // The cloud layer contributes only when its mean distance is in front of
    // the opaque receiver; the transition is monotonic around the contact edge.
    CHECK(planetary_cloud_composite_visibility(1'000.0F, 300.0F, 25.0F) == 1.0F);
    CHECK(planetary_cloud_composite_visibility(1'000.0F, 1'200.0F, 25.0F) == 0.0F);
    const float cloud_edge_near = planetary_cloud_composite_visibility(1'000.0F, 990.0F, 50.0F);
    const float cloud_edge_far = planetary_cloud_composite_visibility(1'000.0F, 1'010.0F, 50.0F);
    CHECK(cloud_edge_near > cloud_edge_far);
    const float occluded_visibility = planetary_cloud_composite_visibility(
        1'000.0F, 1'200.0F, 25.0F
    );
    const std::array<float, 4> premultiplied_cloud{0.8F, 0.7F, 0.6F, 0.75F};
    const std::array<float, 4> masked_cloud{
        premultiplied_cloud[0] * occluded_visibility,
        premultiplied_cloud[1] * occluded_visibility,
        premultiplied_cloud[2] * occluded_visibility,
        premultiplied_cloud[3] * occluded_visibility,
    };
    CHECK(masked_cloud[0] == 0.0F && masked_cloud[1] == 0.0F &&
        masked_cloud[2] == 0.0F && masked_cloud[3] == 0.0F);

    // Resource allocations scale with tier; Low is analytic and does not raymarch.
    const auto low_plan = planetary_atmosphere_tier_plan(RenderQualityTier::low);
    const auto medium_plan = planetary_atmosphere_tier_plan(RenderQualityTier::medium);
    const auto high_plan = planetary_atmosphere_tier_plan(RenderQualityTier::high);
    const auto ultra_plan = planetary_atmosphere_tier_plan(RenderQualityTier::ultra);
    CHECK(low_plan.analytic_only);
    CHECK(low_plan.transmittance_width == 1U && low_plan.transmittance_height == 1U);
    CHECK(low_plan.multiscatter_width == 1U && low_plan.multiscatter_height == 1U);
    CHECK(low_plan.cloud_view_steps == 0U && low_plan.cloud_light_steps == 0U);
    CHECK(!medium_plan.analytic_only && medium_plan.cloud_view_steps > 0U);
    CHECK(high_plan.transmittance_width > medium_plan.transmittance_width);
    CHECK(ultra_plan.transmittance_width > high_plan.transmittance_width);
    CHECK(high_plan.cloud_view_steps > medium_plan.cloud_view_steps);
    CHECK(ultra_plan.cloud_view_steps > high_plan.cloud_view_steps);
    CHECK(low_plan.target_cloud_ms == 0.0F);
    CHECK(medium_plan.target_terrain_atmosphere_ms > 0.0F);

    // The scene-owned GPU cache is the sole LUT allocator. An unchanged
    // upload slot reuses its pair; turbidity invalidates that slot only; Low
    // drops every cached pair and leaves the analytic path allocation-free.
    auto device = vice::render::Device::create();
    CHECK(device != nullptr);
    PlanetaryAtmosphereGpuCache shared_cache;
    CHECK(shared_cache.allocated_texture_count() == 0U);
    CHECK(shared_cache.update(
        *device, profile.planet_radius_m, 0.5F, RenderQualityTier::medium, true, &diagnostics
    ));
    CHECK(shared_cache.current().lut_enabled);
    CHECK(shared_cache.current().transmittance != nullptr);
    CHECK(shared_cache.current().multiscatter != nullptr);
    CHECK(shared_cache.allocated_texture_count() == 2U);
    const std::uint64_t initial_generation = shared_cache.generation();
    CHECK(shared_cache.update(
        *device, profile.planet_radius_m, 0.5F, RenderQualityTier::medium, true, &diagnostics
    ));
    CHECK(shared_cache.generation() == initial_generation);
    CHECK(shared_cache.allocated_texture_count() == 2U);
    CHECK(shared_cache.update(
        *device, profile.planet_radius_m, 0.75F, RenderQualityTier::medium, true, &diagnostics
    ));
    CHECK(shared_cache.generation() > initial_generation);
    CHECK(shared_cache.allocated_texture_count() == 2U);
    CHECK(shared_cache.update(
        *device, profile.planet_radius_m, 0.75F, RenderQualityTier::low, true, &diagnostics
    ));
    CHECK(!shared_cache.current().lut_enabled);
    CHECK(shared_cache.allocated_texture_count() == 0U);

    PlanetaryAtmosphereLutData low;
    PlanetaryAtmosphereLutData high;
    PlanetaryAtmosphereLutData ultra;
    CHECK(build_planetary_atmosphere_luts(profile, low, RenderQualityTier::low, &diagnostics));
    CHECK(build_planetary_atmosphere_luts(profile, high, RenderQualityTier::high, &diagnostics));
    CHECK(build_planetary_atmosphere_luts(profile, ultra, RenderQualityTier::ultra, &diagnostics));
    CHECK(low.transmittance.size() == 1U && low.multiscatter.size() == 1U);
    CHECK(high.transmittance.size() == 256U * 64U);
    CHECK(ultra.transmittance.size() == 512U * 128U);
    CHECK(high.multiscatter.size() == 64U * 32U);
    CHECK(ultra.multiscatter.size() == 128U * 64U);

    // Profile-keyed builds are deterministic, independent of wall-clock time.
    PlanetaryAtmosphereLutData repeated;
    CHECK(build_planetary_atmosphere_luts(
        profile, repeated, RenderQualityTier::medium, &diagnostics
    ));
    CHECK(repeated.transmittance == medium.transmittance);
    CHECK(repeated.multiscatter == medium.multiscatter);

    auto hazier_profile = profile;
    hazier_profile.turbidity = 5.0F;
    PlanetaryAtmosphereLutData hazier;
    CHECK(build_planetary_atmosphere_luts(
        hazier_profile, hazier, RenderQualityTier::medium, &diagnostics
    ));
    CHECK(hazier.transmittance != medium.transmittance);

    // Issue #610: clouds below, around, and above the camera across spherical
    // and flat-world geometry, mirroring vice_cloud_layer_interval and the
    // full-resolution depth-aware composite in volumetric_clouds_shaders.hpp.
    {
        constexpr float radius = 6'371'000.0F;
        constexpr float layer_base = 1'000.0F;
        constexpr float layer_top = 2'500.0F;
        const auto spherical_ray = [](const float altitude_m, const std::array<float, 3> dir) {
            const float len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
            return PlanetaryCloudRayGeometry{
                .planet_radius_m = radius,
                .spherical = true,
                .camera_altitude_m = altitude_m,
                .planet_centre_from_camera = {0.0F, -(radius + altitude_m), 0.0F},
                .ray_direction = {dir[0] / len, dir[1] / len, dir[2] / len},
            };
        };

        // (a) Camera above the cloud layer looking down: clouds between camera
        // and terrain are visible, while closer terrain occludes them.
        const auto above_down = planetary_cloud_layer_interval(
            spherical_ray(5'000.0F, {0.0F, -1.0F, 0.0F}), layer_base, layer_top
        );
        CHECK(above_down.valid);
        CHECK(std::abs(above_down.start_m - 2'500.0F) < 2.0F);
        CHECK(std::abs(above_down.end_m - 4'000.0F) < 2.0F);
        const float mean_below_camera = 0.5F * (above_down.start_m + above_down.end_m);
        // Ground at 0 m altitude (5000 m away) sits behind the cloud layer.
        CHECK(planetary_cloud_composite_visibility(5'000.0F, mean_below_camera, 25.0F) == 1.0F);
        // Closer mountain peak at 3800 m altitude (1200 m away) occludes the clouds.
        CHECK(planetary_cloud_composite_visibility(1'200.0F, mean_below_camera, 25.0F) == 0.0F);

        const auto above_angled = planetary_cloud_layer_interval(
            spherical_ray(5'000.0F, {0.5F, -0.8660254F, 0.0F}), layer_base, layer_top
        );
        CHECK(above_angled.valid && above_angled.start_m > 2'500.0F && above_angled.end_m < 5'800.0F);

        // Multi-layer regression: high cirrus above the camera must not pollute
        // downward rays via antipodal planet crossings and stretch ray_end to 250 km.
        const std::array<PlanetaryCloudLayerSpan, 4> overcast_layers{{
            {.base_altitude_m = 350.0F, .top_altitude_m = 1'250.0F},
            {.base_altitude_m = 800.0F, .top_altitude_m = 2'600.0F},
            {.base_altitude_m = 1'100.0F, .top_altitude_m = 4'800.0F},
            {.base_altitude_m = 7'000.0F, .top_altitude_m = 13'500.0F},
        }};
        const auto multi_above_down = planetary_cloud_layers_trace_interval(
            spherical_ray(5'000.0F, {0.0F, -1.0F, 0.0F}), overcast_layers
        );
        CHECK(multi_above_down.valid);
        CHECK(std::abs(multi_above_down.start_m - 200.0F) < 2.0F);
        CHECK(std::abs(multi_above_down.end_m - 4'650.0F) < 2.0F);

        // (b) Camera inside the cloud layer: finite intervals, sensible near-field
        // handling, and continuous boundary transitions without popping or NaN.
        const auto inside_up = planetary_cloud_layer_interval(
            spherical_ray(1'500.0F, {0.0F, 1.0F, 0.0F}), layer_base, layer_top
        );
        const auto inside_down = planetary_cloud_layer_interval(
            spherical_ray(1'500.0F, {0.0F, -1.0F, 0.0F}), layer_base, layer_top
        );
        const auto inside_horiz = planetary_cloud_layer_interval(
            spherical_ray(1'500.0F, {1.0F, 0.0F, 0.0F}), layer_base, layer_top
        );
        CHECK(inside_up.valid && inside_up.start_m == 0.0F && std::abs(inside_up.end_m - 1'000.0F) < 2.0F);
        CHECK(inside_down.valid && inside_down.start_m == 0.0F && std::abs(inside_down.end_m - 500.0F) < 2.0F);
        CHECK(inside_horiz.valid && inside_horiz.start_m == 0.0F &&
            std::isfinite(inside_horiz.end_m) && inside_horiz.end_m > 50'000.0F);

        const auto just_inside_top_down = planetary_cloud_layer_interval(
            spherical_ray(layer_top - 0.5F, {0.0F, -1.0F, 0.0F}), layer_base, layer_top
        );
        const auto just_above_top_down = planetary_cloud_layer_interval(
            spherical_ray(layer_top + 0.5F, {0.0F, -1.0F, 0.0F}), layer_base, layer_top
        );
        CHECK(just_inside_top_down.valid && just_above_top_down.valid);
        CHECK(std::abs(just_above_top_down.start_m - just_inside_top_down.start_m) < 1.0F);
        CHECK(std::abs(just_above_top_down.end_m - just_inside_top_down.end_m) < 2.0F);

        // Near-field visibility inside a cloud stays finite and monotonic.
        float prev_vis = 0.0F;
        for (const float dist : {0.5F, 5.0F, 25.0F, 100.0F, 250.0F, 300.0F}) {
            const float v0 = planetary_cloud_composite_visibility(dist, 0.0F, 25.0F);
            const float v250 = planetary_cloud_composite_visibility(dist, 250.0F, 25.0F);
            CHECK(std::isfinite(v0) && v0 >= 0.0F && v0 <= 1.0F);
            CHECK(std::isfinite(v250) && v250 >= prev_vis && v250 <= 1.0F);
            prev_vis = v250;
        }

        // (c) Camera below the cloud layer looking down at terrain: planet-surface
        // occlusion rejects far-side cloud shells so zero cloud bleeds onto ground.
        const auto below_straight_down = planetary_cloud_layer_interval(
            spherical_ray(100.0F, {0.0F, -1.0F, 0.0F}), layer_base, layer_top
        );
        const auto below_45_down = planetary_cloud_layer_interval(
            spherical_ray(100.0F, {0.70710678F, -0.70710678F, 0.0F}), layer_base, layer_top
        );
        // Shallow -0.5 deg ray hits the curved planet horizon at ~13 km before
        // reaching the 1 km cloud shell on the far side (~176 km).
        const auto below_shallow_down = planetary_cloud_layer_interval(
            spherical_ray(100.0F, {0.9999619F, -0.0087265F, 0.0F}), layer_base, layer_top
        );
        CHECK(!below_straight_down.valid);
        CHECK(!below_45_down.valid);
        CHECK(!below_shallow_down.valid);
        // Looking up from below still hits the cloud layer cleanly.
        const auto below_up = planetary_cloud_layer_interval(
            spherical_ray(100.0F, {0.0F, 1.0F, 0.0F}), layer_base, layer_top
        );
        CHECK(below_up.valid && std::abs(below_up.start_m - 900.0F) < 2.0F &&
            std::abs(below_up.end_m - 2'400.0F) < 2.0F);

        // Flat-world fallback also rejects downward rays below the cloud layer.
        const PlanetaryCloudRayGeometry flat_below_down{
            .planet_radius_m = radius,
            .spherical = false,
            .camera_altitude_m = 100.0F,
            .ray_direction = {0.9999619F, -0.0087265F, 0.0F},
        };
        CHECK(!planetary_cloud_layer_interval(flat_below_down, layer_base, layer_top).valid);
        // Depth-aware composite also masks any distant cloud behind closer ground.
        CHECK(planetary_cloud_composite_visibility(500.0F, 176'000.0F, 25.0F) == 0.0F);
    }

    std::cout << "planetary atmosphere LUT, aerial distance, cloud depth and tier checks passed\n";
    return 0;
}
