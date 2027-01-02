#include <fstream>
#include <iterator>
#include <string>

#ifndef VICE_SOURCE_DIR
#error VICE_SOURCE_DIR must be defined for night-environment shader tests
#endif

int main() {
    const std::string path = std::string(VICE_SOURCE_DIR) +
        "/engine/runtime/src/sky_shaders.hpp";
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return 1;
    const std::string source{
        std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()
    };
    if (source.find("sizeof(SkyConstants) == 400U") == std::string::npos) return 2;
    if (source.find("offsetof(SkyConstants, night_environment) == 352U") == std::string::npos) return 3;
    if (source.find("float4 night_environment;") == std::string::npos) return 4;
    if (source.find("offsetof(SkyConstants, storm_flash) == 368U") == std::string::npos) return 8;
    if (source.find("float4 storm_flash;") == std::string::npos) return 9;
    if (source.find("offsetof(SkyConstants, polarization_parameters) == 384U") == std::string::npos) return 12;
    if (source.find("float4 polarization_parameters;") == std::string::npos) return 13;

    const auto hlsl_start = source.find("float3 vice_sky_radiance(float3 view_direction) {");
    const auto hlsl_end = source.find("float3 vice_sky_view_direction", hlsl_start);
    const auto metal_start = source.find(
        "float3 vice_sky_radiance(float3 view_direction, constant SkyFrame& frame,"
    );
    const auto metal_end = source.find("float3 vice_sky_view_direction", metal_start);
    if (hlsl_start == std::string::npos || hlsl_end == std::string::npos ||
        metal_start == std::string::npos || metal_end == std::string::npos) return 5;
    const std::string hlsl = source.substr(hlsl_start, hlsl_end - hlsl_start);
    const std::string metal = source.substr(metal_start, metal_end - metal_start);
    for (const char* token : {"night_environment.x", "night_environment.yzw", "city_horizon_profile"}) {
        if (hlsl.find(token) == std::string::npos) return 6;
        if (metal.find(token) == std::string::npos) return 7;
    }
    const auto hlsl_flash = hlsl.find("storm_flash.w");
    const auto metal_flash = metal.find("frame.storm_flash.w");
    if (hlsl_flash == std::string::npos || metal_flash == std::string::npos) return 10;
    if (hlsl.find("flash_profile") == std::string::npos ||
        metal.find("flash_profile") == std::string::npos) return 11;
    for (const char* token : {"polarization_fraction", "polarization_transmission"}) {
        if (hlsl.find(token) == std::string::npos) return 14;
        if (metal.find(token) == std::string::npos) return 15;
    }
    return 0;
}
