#include <vice/runtime/atmospheric_polarization.hpp>

#include <cmath>
#include <iostream>
#include <limits>

#define CHECK(c) do { if (!(c)) { std::cerr << "atmospheric_polarization_tests failed line " << __LINE__ << ": " #c << '\n'; return __LINE__; } } while (false)

int main() {
    using namespace vice::runtime;
    constexpr float half_pi = 1.57079632679F;

    CHECK(std::abs(runtime_rayleigh_polarization_fraction(0.0F) - 1.0F) < 1.0e-6F);
    CHECK(runtime_rayleigh_polarization_fraction(1.0F) == 0.0F);
    CHECK(runtime_rayleigh_polarization_fraction(-1.0F) == 0.0F);
    CHECK(runtime_rayleigh_polarization_fraction(2.0F) == 0.0F);
    CHECK(runtime_rayleigh_polarization_fraction(
        std::numeric_limits<float>::quiet_NaN()
    ) == 0.0F);

    CHECK(runtime_polarizer_transmission(1.0F, 0.0F, 1.0F) == 1.0F);
    CHECK(std::abs(runtime_polarizer_transmission(1.0F, half_pi, 1.0F)) < 1.0e-6F);
    CHECK(std::abs(runtime_polarizer_transmission(1.0F, half_pi, 0.5F) - 0.5F) < 1.0e-6F);
    CHECK(runtime_polarizer_transmission(1.0F, half_pi, 0.0F) == 1.0F);
    CHECK(runtime_polarizer_transmission(
        std::numeric_limits<float>::quiet_NaN(), 0.0F, 1.0F
    ) == 1.0F);

    return 0;
}
