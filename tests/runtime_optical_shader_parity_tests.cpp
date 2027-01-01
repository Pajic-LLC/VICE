#include <fstream>
#include <iterator>
#include <string>

#ifndef VICE_SOURCE_DIR
#error VICE_SOURCE_DIR must be defined for shader source parity tests
#endif

int main() {
    const std::string path = std::string(VICE_SOURCE_DIR) +
        "/engine/runtime/src/sky_shaders.hpp";
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return 1;
    const std::string source{
        std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()
    };

    const auto hlsl_start = source.find("float3 vice_optical_phenomena(float3 view_direction)");
    const auto hlsl_end = source.find("float3 vice_sky_radiance(float3 view_direction)", hlsl_start);
    const auto metal_start = source.find(
        "float3 vice_optical_phenomena(float3 view_direction, constant SkyFrame& frame)"
    );
    const auto metal_end = source.find(
        "float3 vice_sky_radiance(float3 view_direction, constant SkyFrame& frame",
        metal_start
    );
    if (hlsl_start == std::string::npos || hlsl_end == std::string::npos ||
        metal_start == std::string::npos || metal_end == std::string::npos) return 2;

    const auto metal_source_start = source.find("#include <metal_stdlib>");
    const auto metal_degrees_helper = source.find(
        "float vice_degrees(float radians)", metal_source_start
    );
    if (metal_source_start == std::string::npos || metal_degrees_helper == std::string::npos ||
        metal_degrees_helper > metal_start) return 7;

    const std::string hlsl = source.substr(hlsl_start, hlsl_end - hlsl_start);
    const std::string metal = source.substr(metal_start, metal_end - metal_start);
    constexpr const char* required[] = {
        "secondary_angle",
        "alexander_band",
        "fogbow_profile",
        "arc_target_elevation",
        "precipitation_scatter",
        "glory_profile",
        "glory_gate",
    };
    for (const char* token : required) {
        if (hlsl.find(token) == std::string::npos) return 3;
        if (metal.find(token) == std::string::npos) return 4;
    }

    // Keep both backends' optical gates and reference angles aligned.
    for (const char* token : {"50.8", "46.2", "38.8", "58.0", "64.0", "0.78"}) {
        if (hlsl.find(token) == std::string::npos) return 5;
        if (metal.find(token) == std::string::npos) return 6;
    }
    return 0;
}
