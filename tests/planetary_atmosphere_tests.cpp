#include <vice/runtime/planetary_atmosphere.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "Failed line " << __LINE__ << ": " #condition << '\\n'; \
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

    // The cloud layer contributes only when its mean distance is in front of
    // the opaque receiver; the transition is monotonic around the contact edge.
    CHECK(planetary_cloud_composite_visibility(1'000.0F, 300.0F, 25.0F) == 1.0F);
    CHECK(planetary_cloud_composite_visibility(1'000.0F, 1'200.0F, 25.0F) == 0.0F);
    const float cloud_edge_near = planetary_cloud_composite_visibility(1'000.0F, 990.0F, 50.0F);
    const float cloud_edge_far = planetary_cloud_composite_visibility(1'000.0F, 1'010.0F, 50.0F);
    CHECK(cloud_edge_near > cloud_edge_far);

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

    std::cout << "planetary atmosphere LUT, aerial distance, cloud depth and tier checks passed\\n";
    return 0;
}
