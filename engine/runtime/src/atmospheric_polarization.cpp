#include <vice/runtime/atmospheric_polarization.hpp>

#include <algorithm>
#include <cmath>

namespace vice::runtime {

float runtime_rayleigh_polarization_fraction(const float scattering_cosine) noexcept {
    if (!std::isfinite(scattering_cosine)) return 0.0F;
    const float mu = std::clamp(scattering_cosine, -1.0F, 1.0F);
    const float mu_squared = mu * mu;
    return std::clamp(
        (1.0F - mu_squared) / std::max(1.0F + mu_squared, 1.0e-6F),
        0.0F, 1.0F
    );
}

float runtime_polarizer_transmission(
    const float polarization_fraction,
    const float delta_radians,
    const float filter_strength
) noexcept {
    if (!std::isfinite(polarization_fraction) ||
        !std::isfinite(delta_radians) || !std::isfinite(filter_strength)) {
        return 1.0F;
    }
    const float fraction = std::clamp(polarization_fraction, 0.0F, 1.0F);
    const float strength = std::clamp(filter_strength, 0.0F, 1.0F);
    const float sine = std::sin(delta_radians);
    return std::clamp(
        1.0F - strength * fraction * sine * sine,
        0.0F, 1.0F
    );
}

} // namespace vice::runtime
