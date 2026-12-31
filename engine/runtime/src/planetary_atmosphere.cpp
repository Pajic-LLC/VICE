#include <vice/runtime/planetary_atmosphere.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace vice::runtime {
namespace {

constexpr std::array<float, 3> beta_rayleigh{5.8e-6F, 1.35e-5F, 3.31e-5F};
constexpr float beta_mie_base = 2.1e-5F;
constexpr float beta_ozone_base = 6.5e-7F;

[[nodiscard]] float clamp01(const float value) noexcept {
    return std::clamp(value, 0.0F, 1.0F);
}

[[nodiscard]] std::array<float, 3> normalized(const std::array<float, 3> v) noexcept {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(length > 1.0e-6F) || !std::isfinite(length)) return {0.0F, 1.0F, 0.0F};
    return {v[0] / length, v[1] / length, v[2] / length};
}

[[nodiscard]] float dot3(
    const std::array<float, 3> a,
    const std::array<float, 3> b
) noexcept {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

[[nodiscard]] float density_rayleigh(
    const float altitude,
    const PlanetaryAtmosphereProfile& profile
) noexcept {
    return std::exp(-std::max(altitude, 0.0F) /
        std::max(profile.rayleigh_scale_height_m, 1.0F));
}

[[nodiscard]] float density_mie(
    const float altitude,
    const PlanetaryAtmosphereProfile& profile
) noexcept {
    return std::exp(-std::max(altitude, 0.0F) /
        std::max(profile.mie_scale_height_m, 1.0F));
}

[[nodiscard]] float density_ozone(
    const float altitude,
    const PlanetaryAtmosphereProfile& profile
) noexcept {
    const float normalized = (altitude - profile.ozone_centre_height_m) /
        std::max(profile.ozone_half_width_m, 1.0F);
    return std::exp(-0.5F * normalized * normalized);
}

[[nodiscard]] std::array<float, 3> optical_depth(
    const PlanetaryAtmosphereProfile& profile,
    const float altitude_m,
    const float zenith_cosine
) noexcept {
    const float planet_radius = profile.planet_radius_m;
    const float origin_radius = planet_radius + std::max(altitude_m, 0.0F);
    const float outer_radius = planet_radius + profile.atmosphere_height_m;
    const float mu = std::clamp(zenith_cosine, -1.0F, 1.0F);
    const float discriminant = origin_radius * origin_radius * mu * mu -
        (origin_radius * origin_radius - outer_radius * outer_radius);
    if (discriminant < 0.0F) return {};

    float end_distance = -origin_radius * mu + std::sqrt(discriminant);
    if (!(end_distance > 0.0F) || !std::isfinite(end_distance)) return {};

    // Downward rays terminate at the first ground intersection rather than
    // integrating through the planet's far side.
    const float ground_discriminant = origin_radius * origin_radius * mu * mu -
        (origin_radius * origin_radius - planet_radius * planet_radius);
    if (mu < 0.0F && ground_discriminant >= 0.0F) {
        const float ground_distance = -origin_radius * mu -
            std::sqrt(ground_discriminant);
        if (ground_distance > 0.0F) end_distance = std::min(end_distance, ground_distance);
    }

    constexpr std::uint32_t steps = 32U;
    const float step = end_distance / static_cast<float>(steps);
    std::array<float, 3> tau{};
    const float mie_scale = profile.mie_strength *
        std::clamp(profile.turbidity / 2.0F, 0.25F, 8.0F);
    for (std::uint32_t index = 0U; index < steps; ++index) {
        const float distance = (static_cast<float>(index) + 0.5F) * step;
        const float radius = std::sqrt(std::max(
            origin_radius * origin_radius + distance * distance +
                2.0F * origin_radius * mu * distance,
            planet_radius * planet_radius
        ));
        const float height = std::max(radius - planet_radius, 0.0F);
        const float rayleigh = density_rayleigh(height, profile) * profile.rayleigh_strength;
        const float mie = density_mie(height, profile) * mie_scale;
        const float ozone = density_ozone(height, profile) * profile.ozone_strength;
        for (std::size_t channel = 0U; channel < 3U; ++channel) {
            const float extinction = beta_rayleigh[channel] * rayleigh +
                beta_mie_base * mie + beta_ozone_base * ozone *
                    (channel == 0U ? 0.72F : (channel == 1U ? 1.0F : 0.18F));
            tau[channel] += extinction * step;
        }
    }
    return tau;
}

[[nodiscard]] std::array<float, 3> transmittance_at(
    const PlanetaryAtmosphereProfile& profile,
    const float altitude,
    const float mu
) noexcept {
    const auto tau = optical_depth(profile, altitude, mu);
    return {
        std::exp(-std::clamp(tau[0], 0.0F, 80.0F)),
        std::exp(-std::clamp(tau[1], 0.0F, 80.0F)),
        std::exp(-std::clamp(tau[2], 0.0F, 80.0F)),
    };
}

[[nodiscard]] std::array<float, 3> bilinear_sample(
    const std::vector<std::array<float, 4>>& values,
    const std::uint32_t width,
    const std::uint32_t height,
    const float u,
    const float v
) noexcept {
    if (values.size() != static_cast<std::size_t>(width) * height ||
        width == 0U || height == 0U) return {1.0F, 1.0F, 1.0F};
    const float px = clamp01(u) * static_cast<float>(width - 1U);
    const float py = clamp01(v) * static_cast<float>(height - 1U);
    const auto x0 = static_cast<std::uint32_t>(px);
    const auto y0 = static_cast<std::uint32_t>(py);
    const auto x1 = std::min(x0 + 1U, width - 1U);
    const auto y1 = std::min(y0 + 1U, height - 1U);
    const float tx = px - static_cast<float>(x0);
    const float ty = py - static_cast<float>(y0);
    std::array<float, 3> result{};
    for (std::size_t channel = 0U; channel < 3U; ++channel) {
        const float a = std::lerp(values[static_cast<std::size_t>(y0) * width + x0][channel],
            values[static_cast<std::size_t>(y0) * width + x1][channel], tx);
        const float b = std::lerp(values[static_cast<std::size_t>(y1) * width + x0][channel],
            values[static_cast<std::size_t>(y1) * width + x1][channel], tx);
        result[channel] = std::lerp(a, b, ty);
    }
    return result;
}

} // namespace

bool planetary_atmosphere_profile_valid(
    const PlanetaryAtmosphereProfile& p
) noexcept {
    return std::isfinite(p.planet_radius_m) && p.planet_radius_m >= 100'000.0F &&
        std::isfinite(p.atmosphere_height_m) && p.atmosphere_height_m > 1'000.0F &&
        std::isfinite(p.rayleigh_scale_height_m) && p.rayleigh_scale_height_m > 0.0F &&
        std::isfinite(p.mie_scale_height_m) && p.mie_scale_height_m > 0.0F &&
        std::isfinite(p.ozone_centre_height_m) && p.ozone_centre_height_m >= 0.0F &&
        std::isfinite(p.ozone_half_width_m) && p.ozone_half_width_m > 0.0F &&
        std::isfinite(p.rayleigh_strength) && p.rayleigh_strength >= 0.0F &&
        std::isfinite(p.mie_strength) && p.mie_strength >= 0.0F &&
        std::isfinite(p.ozone_strength) && p.ozone_strength >= 0.0F &&
        std::isfinite(p.turbidity) && p.turbidity >= 0.0F;
}

PlanetaryAtmosphereTierPlan planetary_atmosphere_tier_plan(
    const RenderQualityTier tier
) noexcept {
    switch (tier) {
    case RenderQualityTier::low:
        return {
            .analytic_only = true,
            .transmittance_width = 1U, .transmittance_height = 1U,
            .multiscatter_width = 1U, .multiscatter_height = 1U,
            .cloud_resolution_scale = 1U, .cloud_view_steps = 0U,
            .cloud_light_steps = 0U,
            .target_terrain_atmosphere_ms = 0.25F, .target_cloud_ms = 0.0F,
        };
    case RenderQualityTier::automatic:
    case RenderQualityTier::medium:
        return {
            .analytic_only = false,
            .transmittance_width = 128U, .transmittance_height = 32U,
            .multiscatter_width = 32U, .multiscatter_height = 16U,
            .cloud_resolution_scale = 4U, .cloud_view_steps = 12U,
            .cloud_light_steps = 2U,
            .target_terrain_atmosphere_ms = 0.8F, .target_cloud_ms = 2.0F,
        };
    case RenderQualityTier::high:
        return {
            .analytic_only = false,
            .transmittance_width = 256U, .transmittance_height = 64U,
            .multiscatter_width = 64U, .multiscatter_height = 32U,
            .cloud_resolution_scale = 2U, .cloud_view_steps = 32U,
            .cloud_light_steps = 5U,
            .target_terrain_atmosphere_ms = 1.6F, .target_cloud_ms = 3.8F,
        };
    case RenderQualityTier::ultra:
        return {
            .analytic_only = false,
            .transmittance_width = 512U, .transmittance_height = 128U,
            .multiscatter_width = 128U, .multiscatter_height = 64U,
            .cloud_resolution_scale = 1U, .cloud_view_steps = 48U,
            .cloud_light_steps = 8U,
            .target_terrain_atmosphere_ms = 2.5F, .target_cloud_ms = 6.0F,
        };
    }
    return planetary_atmosphere_tier_plan(RenderQualityTier::medium);
}

bool build_planetary_atmosphere_luts(
    const PlanetaryAtmosphereProfile& profile,
    PlanetaryAtmosphereLutData& output,
    const RenderQualityTier tier,
    std::string* const diagnostics
) {
    if (!planetary_atmosphere_profile_valid(profile)) {
        if (diagnostics != nullptr) *diagnostics = "Planetary atmosphere profile is invalid.";
        return false;
    }
    const PlanetaryAtmosphereTierPlan plan = planetary_atmosphere_tier_plan(tier);
    PlanetaryAtmosphereLutData next;
    next.profile = profile;
    next.transmittance_width = plan.transmittance_width;
    next.transmittance_height = plan.transmittance_height;
    next.multiscatter_width = plan.multiscatter_width;
    next.multiscatter_height = plan.multiscatter_height;
    next.transmittance.resize(
        static_cast<std::size_t>(next.transmittance_width) *
        next.transmittance_height
    );
    next.multiscatter.resize(
        static_cast<std::size_t>(next.multiscatter_width) *
        next.multiscatter_height
    );

    for (std::uint32_t y = 0U; y < next.transmittance_height; ++y) {
        const float altitude = next.transmittance_height > 1U
            ? profile.atmosphere_height_m * static_cast<float>(y) /
                static_cast<float>(next.transmittance_height - 1U)
            : 0.0F;
        for (std::uint32_t x = 0U; x < next.transmittance_width; ++x) {
            const float mu = next.transmittance_width > 1U
                ? -1.0F + 2.0F * static_cast<float>(x) /
                    static_cast<float>(next.transmittance_width - 1U)
                : 1.0F;
            const auto value = transmittance_at(profile, altitude, mu);
            next.transmittance[static_cast<std::size_t>(y) *
                next.transmittance_width + x] =
                {value[0], value[1], value[2], 1.0F};
        }
    }

    // A compact Hillaire-style multiple-scattering approximation. It integrates
    // the directional single-scattering source over a fixed angular quadrature;
    // the expensive radial optical-depth integration is done only at profile
    // creation, never in the per-frame shader.
    constexpr std::array<float, 8> angular_samples{
        -0.91F, -0.68F, -0.42F, -0.14F, 0.14F, 0.42F, 0.68F, 0.91F,
    };
    for (std::uint32_t y = 0U; y < next.multiscatter_height; ++y) {
        const float altitude = next.multiscatter_height > 1U
            ? profile.atmosphere_height_m * static_cast<float>(y) /
                static_cast<float>(next.multiscatter_height - 1U)
            : 0.0F;
        for (std::uint32_t x = 0U; x < next.multiscatter_width; ++x) {
            const float sun_mu = next.multiscatter_width > 1U
                ? -1.0F + 2.0F * static_cast<float>(x) /
                    static_cast<float>(next.multiscatter_width - 1U)
                : 1.0F;
            const auto sun_t = transmittance_at(profile, altitude, sun_mu);
            std::array<float, 3> integrated{};
            for (const float view_mu : angular_samples) {
                const auto view_t = transmittance_at(profile, altitude, view_mu);
                const float path_loss = 1.0F - (view_t[0] + view_t[1] + view_t[2]) / 3.0F;
                const float sun_loss = 1.0F -
                    (sun_t[0] + sun_t[1] + sun_t[2]) / 3.0F;
                const float horizon_weight = 0.65F + 0.35F * (1.0F - std::abs(view_mu));
                integrated[0] += path_loss * sun_loss * horizon_weight * 0.22F;
                integrated[1] += path_loss * sun_loss * horizon_weight * 0.38F;
                integrated[2] += path_loss * sun_loss * horizon_weight * 0.62F;
            }
            const float scale = 1.0F / static_cast<float>(angular_samples.size());
            auto& texel = next.multiscatter[
                static_cast<std::size_t>(y) *
                    next.multiscatter_width + x
            ];
            texel = {
                std::clamp(integrated[0] * scale, 0.0F, 1.0F),
                std::clamp(integrated[1] * scale, 0.0F, 1.0F),
                std::clamp(integrated[2] * scale, 0.0F, 1.0F),
                1.0F,
            };
        }
    }
    output = std::move(next);
    if (diagnostics != nullptr) diagnostics->clear();
    return true;
}

bool build_planetary_atmosphere_luts(
    const PlanetaryAtmosphereProfile& profile,
    PlanetaryAtmosphereLutData& output,
    std::string* const diagnostics
) {
    return build_planetary_atmosphere_luts(
        profile, output, RenderQualityTier::medium, diagnostics
    );
}

std::array<float, 3> sample_planetary_transmittance(
    const PlanetaryAtmosphereLutData& lut,
    const float altitude_m,
    const float view_zenith_cosine
) noexcept {
    const float altitude_uv = clamp01(altitude_m /
        std::max(lut.profile.atmosphere_height_m, 1.0F));
    const float zenith_uv = clamp01(view_zenith_cosine * 0.5F + 0.5F);
    return bilinear_sample(lut.transmittance,
        lut.transmittance_width,
        lut.transmittance_height,
        zenith_uv, altitude_uv);
}

std::array<float, 3> sample_planetary_multiscatter(
    const PlanetaryAtmosphereLutData& lut,
    const float altitude_m,
    const float sun_zenith_cosine
) noexcept {
    const float altitude_uv = clamp01(altitude_m /
        std::max(lut.profile.atmosphere_height_m, 1.0F));
    const float sun_uv = clamp01(sun_zenith_cosine * 0.5F + 0.5F);
    return bilinear_sample(lut.multiscatter,
        lut.multiscatter_width,
        lut.multiscatter_height,
        sun_uv, altitude_uv);
}

PlanetaryAerialPerspective evaluate_planetary_aerial_perspective(
    const PlanetaryAtmosphereLutData& lut,
    const std::array<float, 3> centre_from_camera,
    const std::array<float, 3> point_from_camera,
    const std::array<float, 3> sun_direction
) noexcept {
    PlanetaryAerialPerspective result;
    const std::array<float, 3> ray{
        point_from_camera[0], point_from_camera[1], point_from_camera[2]
    };
    const float distance = std::sqrt(dot3(ray, ray));
    if (!(distance > 0.01F) || !std::isfinite(distance)) return result;
    const std::array<float, 3> ray_direction{
        ray[0] / distance, ray[1] / distance, ray[2] / distance
    };
    const float centre_radius = std::sqrt(dot3(centre_from_camera, centre_from_camera));
    const float camera_altitude = std::max(
        centre_radius - lut.profile.planet_radius_m, 0.0F
    );
    const std::array<float, 3> camera_up = normalized({
        -centre_from_camera[0], -centre_from_camera[1], -centre_from_camera[2]
    });
    const std::array<float, 3> point_from_centre{
        point_from_camera[0] - centre_from_camera[0],
        point_from_camera[1] - centre_from_camera[1],
        point_from_camera[2] - centre_from_camera[2],
    };
    const float point_radius = std::sqrt(dot3(point_from_centre, point_from_centre));
    const float point_altitude = std::max(
        point_radius - lut.profile.planet_radius_m, 0.0F
    );
    const std::array<float, 3> point_up = normalized(point_from_centre);
    const float camera_mu = dot3(ray_direction, camera_up);
    const float point_mu = dot3(ray_direction, point_up);
    const auto camera_transmittance = sample_planetary_transmittance(
        lut, camera_altitude, camera_mu
    );
    const auto point_transmittance = sample_planetary_transmittance(
        lut, point_altitude, point_mu
    );
    for (std::size_t channel = 0U; channel < 3U; ++channel) {
        result.transmittance[channel] = std::clamp(
            camera_transmittance[channel] /
                std::max(point_transmittance[channel], 1.0e-4F),
            0.0F, 1.0F
        );
    }
    const auto sun = normalized(sun_direction);
    const float sun_mu = dot3(sun, camera_up);
    const auto multiple = sample_planetary_multiscatter(
        lut, camera_altitude, sun_mu
    );

    const float mean_altitude = std::max(
        0.5F * (camera_altitude + point_altitude), 0.0F
    );
    const float rayleigh = density_rayleigh(mean_altitude, lut.profile) *
        lut.profile.rayleigh_strength;
    const float mie = density_mie(mean_altitude, lut.profile) *
        lut.profile.mie_strength *
        std::clamp(lut.profile.turbidity / 2.0F, 0.25F, 8.0F);
    const float ozone = density_ozone(mean_altitude, lut.profile) *
        lut.profile.ozone_strength;
    const float mu = std::clamp(dot3(ray_direction, sun), -1.0F, 1.0F);
    constexpr float phase_pi = 3.14159265358979323846F;
    const float rayleigh_phase = (3.0F / (16.0F * phase_pi)) * (1.0F + mu * mu);
    constexpr float mie_g = 0.76F;
    const float mie_denominator = std::max(
        1.0F + mie_g * mie_g - 2.0F * mie_g * mu, 1.0e-4F
    );
    const float mie_phase = ((1.0F - mie_g * mie_g) / (4.0F * phase_pi)) /
        std::pow(mie_denominator, 1.5F);
    const float solar_elevation = dot3(sun, point_up);
    const float solar_t = clamp01((solar_elevation + 0.06F) / 0.085F);
    const float solar_visibility = solar_t * solar_t * (3.0F - 2.0F * solar_t);

    for (std::size_t channel = 0U; channel < 3U; ++channel) {
        const float beta_r = beta_rayleigh[channel] * rayleigh;
        const float beta_m = beta_mie_base * mie;
        const float beta_o = beta_ozone_base * ozone *
            (channel == 0U ? 0.72F : (channel == 1U ? 1.0F : 0.18F));
        const float extinction = std::max(beta_r + beta_m + beta_o, 1.0e-8F);
        const float single_scattering =
            (beta_r * rayleigh_phase + beta_m * mie_phase) / extinction;
        result.in_scattering[channel] =
            single_scattering * (1.0F - result.transmittance[channel]) *
                solar_visibility +
            multiple[channel] * (1.0F - result.transmittance[channel]);
    }
    return result;
}

float planetary_atmosphere_transmittance_for_optical_depth(
    const float optical_depth_value
) noexcept {
    if (!std::isfinite(optical_depth_value)) return 0.0F;
    return std::exp(-std::clamp(optical_depth_value, 0.0F, 80.0F));
}

float planetary_cloud_composite_visibility(
    const float scene_distance_m,
    const float cloud_mean_distance_m,
    const float transition_width_m
) noexcept {
    if (!std::isfinite(cloud_mean_distance_m) || cloud_mean_distance_m < 0.0F) return 0.0F;
    if (!std::isfinite(scene_distance_m) || scene_distance_m <= 0.0F) return 1.0F;
    const float half_width = std::max(
        std::isfinite(transition_width_m) ? transition_width_m : 0.0F, 0.01F
    );
    const float edge = scene_distance_m - cloud_mean_distance_m;
    return clamp01((edge + half_width) / (2.0F * half_width));
}

namespace {

[[nodiscard]] int cloud_shell_roots(
    const PlanetaryCloudRayGeometry& geometry,
    const float altitude_m,
    float& first,
    float& second
) noexcept {
    const float radius = std::max(geometry.planet_radius_m, 100'000.0F);
    first = -1.0F;
    second = -1.0F;
    const auto ray = geometry.ray_direction;
    if (geometry.spherical) {
        const auto centre = geometry.planet_centre_from_camera;
        const float shell_radius = radius + altitude_m;
        const float b = dot3(ray, centre);
        const float c = dot3(centre, centre) - shell_radius * shell_radius;
        const float discriminant = b * b - c;
        if (discriminant < 0.0F) return 0;
        const float root = std::sqrt(discriminant);
        first = b - root;
        second = b + root;
        return 2;
    }
    const float curvature = (1.0F - ray[1] * ray[1]) / (2.0F * radius);
    const float offset = geometry.camera_altitude_m - altitude_m;
    if (curvature < 1.0e-9F) {
        if (std::abs(ray[1]) < 1.0e-6F) return 0;
        first = -offset / ray[1];
        return 1;
    }
    const float discriminant = ray[1] * ray[1] - 4.0F * curvature * offset;
    if (discriminant < 0.0F) return 0;
    const float root = std::sqrt(discriminant);
    const float r0 = (-ray[1] - root) / (2.0F * curvature);
    const float r1 = (-ray[1] + root) / (2.0F * curvature);
    first = std::min(r0, r1);
    second = std::max(r0, r1);
    return 2;
}

[[nodiscard]] float cloud_ground_hit_distance(
    const PlanetaryCloudRayGeometry& geometry
) noexcept {
    const float radius = std::max(geometry.planet_radius_m, 100'000.0F);
    const auto ray = geometry.ray_direction;
    if (geometry.spherical) {
        const auto centre = geometry.planet_centre_from_camera;
        const float b = dot3(ray, centre);
        const float c = dot3(centre, centre) - radius * radius;
        if (b <= 0.0F) return -1.0F;
        if (c <= 0.0F) return 0.0F;
        const float discriminant = b * b - c;
        if (discriminant < 0.0F) return -1.0F;
        return std::max(b - std::sqrt(discriminant), 0.0F);
    }
    if (geometry.camera_altitude_m <= 0.0F) {
        return ray[1] < 0.0F ? 0.0F : -1.0F;
    }
    float g0 = -1.0F;
    float g1 = -1.0F;
    const int count = cloud_shell_roots(geometry, 0.0F, g0, g1);
    if (count > 0 && g0 >= 0.0F) return g0;
    if (count > 1 && g1 >= 0.0F) return g1;
    return -1.0F;
}

} // namespace

PlanetaryCloudInterval planetary_cloud_layer_interval(
    const PlanetaryCloudRayGeometry& geometry,
    const float base_altitude_m,
    const float top_altitude_m
) noexcept {
    if (!std::isfinite(base_altitude_m) || !std::isfinite(top_altitude_m) ||
        top_altitude_m <= base_altitude_m) {
        return {};
    }
    const float radius = std::max(geometry.planet_radius_m, 100'000.0F);
    const float camera_altitude = geometry.spherical
        ? std::sqrt(dot3(geometry.planet_centre_from_camera, geometry.planet_centre_from_camera)) - radius
        : geometry.camera_altitude_m;
    float b0 = -1.0F, b1 = -1.0F, t0 = -1.0F, t1 = -1.0F;
    const int base_count = cloud_shell_roots(geometry, base_altitude_m, b0, b1);
    const int top_count = cloud_shell_roots(geometry, top_altitude_m, t0, t1);
    float start = 0.0F;
    if (camera_altitude > top_altitude_m) {
        float entry = -1.0F;
        if (top_count > 0 && t0 >= 0.0F) entry = t0;
        else if (top_count > 1 && t1 >= 0.0F) entry = t1;
        if (entry < 0.0F) return {};
        start = entry;
    } else if (camera_altitude < base_altitude_m) {
        float entry = -1.0F;
        if (base_count > 0 && b0 >= 0.0F) entry = b0;
        else if (base_count > 1 && b1 >= 0.0F) entry = b1;
        if (entry < 0.0F) return {};
        start = entry;
    }
    float exit_distance = 1.0e30F;
    if (base_count > 0 && b0 > start + 0.01F) exit_distance = std::min(exit_distance, b0);
    if (base_count > 1 && b1 > start + 0.01F) exit_distance = std::min(exit_distance, b1);
    if (top_count > 0 && t0 > start + 0.01F) exit_distance = std::min(exit_distance, t0);
    if (top_count > 1 && t1 > start + 0.01F) exit_distance = std::min(exit_distance, t1);
    if (exit_distance > 1.0e29F) {
        if (!geometry.spherical && std::abs(geometry.ray_direction[1]) > 1.0e-6F) {
            const float target = geometry.ray_direction[1] > 0.0F ? top_altitude_m : base_altitude_m;
            exit_distance = (target - camera_altitude) / geometry.ray_direction[1];
        } else {
            return {};
        }
    }
    const float ground_hit = cloud_ground_hit_distance(geometry);
    if (ground_hit >= 0.0F) {
        if (start >= ground_hit) return {};
        exit_distance = std::min(exit_distance, ground_hit);
    }
    if (!(exit_distance > start) || !std::isfinite(start) || !std::isfinite(exit_distance)) {
        return {};
    }
    return PlanetaryCloudInterval{.valid = true, .start_m = start, .end_m = exit_distance};
}

PlanetaryCloudInterval planetary_cloud_layers_trace_interval(
    const PlanetaryCloudRayGeometry& geometry,
    const std::span<const PlanetaryCloudLayerSpan> layers,
    const float max_distance_m
) noexcept {
    if (!(max_distance_m > 0.0F) || !std::isfinite(max_distance_m)) return {};
    float ray_start = 1.0e30F;
    float ray_end = 0.0F;
    for (const auto& layer : layers) {
        const auto interval = planetary_cloud_layer_interval(
            geometry, layer.base_altitude_m, layer.top_altitude_m
        );
        if (!interval.valid) continue;
        const float safe_start = std::max(interval.start_m, 0.0F);
        const float safe_end = std::min(interval.end_m, max_distance_m);
        if (safe_end > safe_start && safe_end > 0.0F) {
            ray_start = std::min(ray_start, safe_start);
            ray_end = std::max(ray_end, safe_end);
        }
    }
    if (ray_start < 1.0e29F && ray_end > ray_start) {
        return PlanetaryCloudInterval{.valid = true, .start_m = ray_start, .end_m = ray_end};
    }
    return {};
}

} // namespace vice::runtime
