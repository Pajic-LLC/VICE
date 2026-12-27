#include <vice/runtime/render_resolution.hpp>

#include <cstdlib>
#include <iostream>
#include <initializer_list>
#include <limits>
#include <string_view>

namespace {
void require(bool condition, std::string_view reason) {
    if (condition) return;
    std::cerr << "render resolution: " << reason << '\n';
    std::exit(1);
}
}

int main() {
    using namespace vice;
    using runtime::RenderResolution;
    using runtime::runtime_render_extent;
    using runtime::parse_render_resolution;
    using runtime::render_resolution_name;

    for (const auto preset : {RenderResolution::p720, RenderResolution::p1080, RenderResolution::native}) {
        require(parse_render_resolution(render_resolution_name(preset)) == preset, "preset round-trip");
    }
    require(!parse_render_resolution("4K") && !parse_render_resolution(""), "reject unsupported requests");

    const auto check = [](std::uint32_t w, std::uint32_t h, RenderResolution preset,
                          std::uint32_t ew, std::uint32_t eh) {
        // Deliberately unrelated logical size/backing scale: the renderer must
        // not edit input, UI or native drawable metadata.
        const platform::WindowMetrics output{800U, 600U, w, h, 2.0F};
        const auto scene = runtime_render_extent(output, preset);
        require(scene.drawable_width == ew && scene.drawable_height == eh, "actual internal pixel extent");
        require(scene.width == output.width && scene.height == output.height &&
            scene.scale_factor == output.scale_factor, "logical/DPI metadata unchanged");
        require(output.drawable_width == w && output.drawable_height == h, "native output not mutated");
    };
    check(3840, 2160, RenderResolution::p1080, 1920, 1080);
    check(3840, 2160, RenderResolution::p720, 1280, 720);
    check(3840, 2160, RenderResolution::native, 3840, 2160);
    check(2560, 1600, RenderResolution::p1080, 1728, 1080); // 16:10 Retina
    check(3440, 1440, RenderResolution::p1080, 1920, 804); // ultrawide
    check(2160, 3840, RenderResolution::p1080, 608, 1080); // portrait
    check(1601, 901, RenderResolution::p720, 1279, 720); // odd output, height bound
    check(1000, 700, RenderResolution::p720, 1000, 700);
    check(1280, 720, RenderResolution::p1080, 1280, 720);
    check(1920, 1080, RenderResolution::p1080, 1920, 1080);
    check(0, 2160, RenderResolution::p1080, 0, 2160); // not drawable
    check(3840, 0, RenderResolution::p1080, 3840, 0);
    constexpr auto huge = std::numeric_limits<std::uint32_t>::max();
    check(huge, huge, RenderResolution::p1080, 1080, 1080);
    check(1, huge, RenderResolution::p1080, 1, 1080);
    check(huge, 1, RenderResolution::p1080, 1920, 1);

    // Resize, fullscreen and preset toggles are independent of previous mode.
    for (const auto preset : {RenderResolution::p720, RenderResolution::p1080}) {
        const auto max_w = preset == RenderResolution::p720 ? 1280U : 1920U;
        const auto max_h = preset == RenderResolution::p720 ? 720U : 1080U;
        for (std::uint32_t w=317U; w<8000U; w+=127U) {
            for (std::uint32_t h=241U; h<5000U; h+=131U) {
                platform::WindowMetrics original{w/2U,h/2U,w,h,2.0F};
                auto result=runtime_render_extent(original,preset);
                const auto rw=result.drawable_width,rh=result.drawable_height;
                require(rw>0U && rh>0U && rw<=w && rh<=h && rw<=max_w && rh<=max_h,
                    "all scene extents are bounded, nonzero and never supersampled");
                const std::uint64_t a=std::uint64_t{rw}*h,b=std::uint64_t{rh}*w;
                require((a>b?a-b:b-a)*2U <= (w>h?w:h), "rounded aspect within half a source-axis unit");
                require(runtime_render_extent(result,preset)==result, "identical cap is idempotent");
                require(runtime_render_extent(original,RenderResolution::native)==original, "native restores drawable");
            }
        }
    }
    std::cout << "Render-resolution presets, bounded aspect, DPI and resize invariants passed.\n";
    return 0;
}
