// Night highlight compression witness (ADR 0060).
// CPU mirror of vice_runtime_tonemap_fs for HLSL and Metal. It checks the
// source contains the night shoulder and cone recovery in both languages,
// then evaluates the same math: colored emissive patches at night stay
// colored and below clip, and daylight is identical to the previous tonemap.
#include <vice/runtime/emissive.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

namespace {

void require(const bool condition, const std::string_view message) {
    if (condition) return;
    std::cerr << "night highlight test failed: " << message << '\n';
    std::exit(1);
}

struct Rgb { float r, g, b; };

float saturate(const float v) { return std::clamp(v, 0.0F, 1.0F); }
float smoothstep(const float e0, const float e1, const float x) {
    const float t = saturate((x - e0) / (e1 - e0));
    return t * t * (3.0F - 2.0F * t);
}
float luma(const Rgb& c) { return 0.2126F * c.r + 0.7152F * c.g + 0.0722F * c.b; }
Rgb scale(const Rgb& c, const float s) { return {c.r * s, c.g * s, c.b * s}; }
Rgb lerp(const Rgb& a, const Rgb& b, const float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
float aces(const float x) {
    return saturate((x * (2.51F * x + 0.03F)) / (x * (2.43F * x + 0.59F) + 0.14F));
}
Rgb filmic(Rgb c) {
    // Default grade: contrast 1.06, saturation 0.94, temperature 0.035.
    c.r *= 1.0F + 0.035F * 0.18F;
    c.b *= 1.0F - 0.035F * 0.18F;
    c = {(c.r - 0.18F) * 1.06F + 0.18F, (c.g - 0.18F) * 1.06F + 0.18F, (c.b - 0.18F) * 1.06F + 0.18F};
    c = {std::max(c.r, 0.0F), std::max(c.g, 0.0F), std::max(c.b, 0.0F)};
    const float gl = luma(c);
    c = {std::max(gl + (c.r - gl) * 0.94F, 0.0F), std::max(gl + (c.g - gl) * 0.94F, 0.0F),
        std::max(gl + (c.b - gl) * 0.94F, 0.0F)};
    const Rgb m{aces(c.r), aces(c.g), aces(c.b)};
    const float l = luma(m);
    const float h = saturate((l - 0.65F) / 0.35F);
    const float d = h * h * (3.0F - 2.0F * h) * 0.42F;
    return {saturate(l + (m.r - l) * (1.0F - d)), saturate(l + (m.g - l) * (1.0F - d)),
        saturate(l + (m.b - l) * (1.0F - d))};
}
float srgb(float v) {
    v = saturate(v);
    return v <= 0.0031308F ? v * 12.92F : 1.055F * std::pow(v, 1.0F / 2.4F) - 0.055F;
}

// fixed == false evaluates the previous tonemap.
Rgb tonemap(Rgb hdr, const float exposure, const float scene_luma, const bool fixed) {
    hdr = scale(hdr, exposure);
    float scotopic = saturate((std::log2(0.03F) - std::log2(std::max(scene_luma, 1.0e-6F))) / 5.0F);
    const float night = fixed ? smoothstep(2.0F, 8.0F, exposure) : 0.0F;
    const float hl = luma(hdr);
    if (night > 0.0F) {
        scotopic *= 1.0F - smoothstep(0.08F, 0.8F, hl) * night;
    }
    const Rgb rod{hl * 0.55F, hl * 0.78F, hl * 1.25F};
    hdr = lerp(hdr, rod, scotopic * 0.72F);
    const float rl = luma(hdr);
    hdr = lerp(Rgb{rl, rl, rl}, hdr, 1.0F - 0.55F * scotopic);
    if (night > 0.0F) {
        const float l = luma(hdr);
        if (l > 0.85F) {
            const float over = l - 0.85F;
            const float compressed = 0.85F + over / (1.0F + over / 0.25F);
            hdr = scale(hdr, (l + (compressed - l) * night) / std::max(l, 1.0e-6F));
        }
    }
    const Rgb m = filmic(hdr);
    return {srgb(m.r), srgb(m.g), srgb(m.b)};
}

float saturation(const Rgb& c) {
    const float mx = std::max({c.r, c.g, c.b});
    const float mn = std::min({c.r, c.g, c.b});
    return mx > 0.0F ? (mx - mn) / mx : 0.0F;
}

std::string read_file(const std::string& path) {
    std::ifstream in(path);
    std::stringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

std::size_t count(const std::string& haystack, const std::string_view needle) {
    std::size_t n = 0;
    for (std::size_t pos = haystack.find(needle); pos != std::string::npos; pos = haystack.find(needle, pos + 1)) ++n;
    return n;
}

} // namespace

int main() {
    const std::string source = read_file(std::string(VICE_SOURCE_DIR) + "/engine/runtime/src/scene_legacy.inc");
    require(!source.empty(), "scene_legacy.inc readable");
    require(count(source, "vice_night_highlight_shoulder(hdr, night)") == 2, "shoulder applied in HLSL and Metal");
    require(count(source, "smoothstep(2.0, 8.0, exposure_state.x)") == 1, "HLSL night gate");
    require(count(source, "smoothstep(2.0f, 8.0f, exposure_state.x)") == 1, "Metal night gate");
    require(count(source, "const float range = 0.25;") == 1 && count(source, "constexpr float range = 0.25f;") == 1,
        "shoulder range matches in HLSL and Metal");

    // Colored emissive patches, legacy unitless values like Bay Run windows.
    struct Patch { const char* name; Rgb color; float intensity; };
    constexpr std::array patches{
        Patch{"warm window", {1.0F, 0.75F, 0.35F}, 0.41F},
        Patch{"warm window bright", {1.0F, 0.75F, 0.35F}, 0.68F},
        Patch{"cool window", {0.6F, 0.8F, 1.0F}, 0.50F},
        Patch{"red tail", {1.0F, 0.05F, 0.02F}, 0.60F},
        Patch{"neutral", {1.0F, 1.0F, 1.0F}, 0.50F},
    };
    const float night_scene_luma = 1.0e-4F;
    for (const float exposure : {60.0F, 86.0F}) {
        for (const auto& patch : patches) {
            const Rgb hdr = scale(patch.color, patch.intensity);
            const Rgb before = tonemap(hdr, exposure, night_scene_luma, false);
            const Rgb after = tonemap(hdr, exposure, night_scene_luma, true);
            const float max_after = std::max({after.r, after.g, after.b});
            std::cerr << patch.name << " exposure=" << exposure
                << " before=" << before.r << ',' << before.g << ',' << before.b
                << " sat=" << saturation(before)
                << " after=" << after.r << ',' << after.g << ',' << after.b
                << " sat=" << saturation(after) << '\n';
            require(max_after < 0.999F, std::string(patch.name) + " stays below clip at night");
            const bool colored = patch.color.r != patch.color.g || patch.color.g != patch.color.b;
            if (colored) {
                require(saturation(after) > 0.03F, std::string(patch.name) + " keeps its color at night");
                require(saturation(after) > saturation(before), std::string(patch.name) + " is more colored than before");
            }
        }
    }

    // Daylight: exposure up to 2.0 must match the previous tonemap exactly.
    for (const float exposure : {0.62F, 1.0F, 1.72F, 2.0F}) {
        for (const auto& patch : patches) {
            for (const float k : {0.05F, 0.5F, 1.0F, 4.0F, 40.0F}) {
                const Rgb hdr = scale(patch.color, k);
                const Rgb a = tonemap(hdr, exposure, 0.2F, false);
                const Rgb b = tonemap(hdr, exposure, 0.2F, true);
                require(a.r == b.r && a.g == b.g && a.b == b.b, "daylight output unchanged");
            }
        }
    }

    // Night stays darker than day.
    const Rgb night_surface = tonemap({0.0004F, 0.0004F, 0.00045F}, 86.0F, night_scene_luma, true);
    const Rgb day_surface = tonemap({0.3F, 0.3F, 0.3F}, 1.0F, 0.2F, true);
    std::cerr << "night surface luma=" << luma(night_surface) << " day surface luma=" << luma(day_surface) << '\n';
    require(luma(night_surface) < luma(day_surface), "night stays darker than day");

    require(vice::runtime::emissive_nits_from_legacy(1.0F) == 250.0F, "legacy unit is 250 nits");
    require(std::abs(vice::runtime::emissive_legacy_from_nits(150.0F) - 0.6F) < 1.0e-6F, "150 nits is 0.6 legacy");
    std::cerr << "Night highlight witness finished\n";
    return 0;
}
