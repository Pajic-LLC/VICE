#pragma once
#include <vice/runtime/module_api.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace vice::runtime {
struct ScreenOverlay {
    std::uint32_t count=0;
    std::array<module::ScreenOverlayRect,module::screen_overlay_capacity> rects{};
};
[[nodiscard]] inline bool valid_overlay_rect(const module::ScreenOverlayRect& r) noexcept {
    auto unit=[](float v){return std::isfinite(v)&&v>=0.F&&v<=1.F;};
    return unit(r.left)&&unit(r.top)&&unit(r.right)&&unit(r.bottom)&&
        r.right>r.left&&r.bottom>r.top&&std::isfinite(r.corner_fraction)&&
        r.corner_fraction>=0.F&&r.corner_fraction<=.5F&&unit(r.color.red)&&
        unit(r.color.green)&&unit(r.color.blue)&&unit(r.color.alpha);
}
[[nodiscard]] inline bool valid_screen_overlay(const ScreenOverlay& o) noexcept {
    if (o.count>o.rects.size()) return false;
    return std::all_of(o.rects.begin(),o.rects.begin()+o.count,valid_overlay_rect);
}
// Never retain a module pointer, reuse stale output or partially admit a
// malformed batch. Frame capacity is host-owned and must remain consistent.
[[nodiscard]] inline ScreenOverlay copy_screen_overlay(const module::Frame& f) noexcept {
    ScreenOverlay result;
    if (!module::screen_overlay_available(f)||f.overlay_count>module::screen_overlay_capacity)
        return result;
    result.count=f.overlay_count;
    std::copy_n(f.overlay,result.count,result.rects.begin());
    if (!valid_screen_overlay(result)) return {};
    return result;
}
struct OverlayVertex {
    std::array<float,2> ndc{};
    std::array<float,2> local_px{};
    std::array<float,3> shape_px{}; // half width, half height, corner radius
    std::array<float,4> rgba{};
};
static_assert(sizeof(OverlayVertex)==44);
struct OverlayMesh {
    std::uint32_t count=0;
    std::array<OverlayVertex,module::screen_overlay_capacity*6> vertices{};
    [[nodiscard]] std::span<const OverlayVertex> view() const noexcept {
        return {vertices.data(),count};
    }
};
[[nodiscard]] inline OverlayMesh make_overlay_mesh(const ScreenOverlay& o,
    std::uint32_t width,std::uint32_t height) noexcept {
    OverlayMesh mesh;
    if (!width||!height||!valid_screen_overlay(o)) return mesh;
    const float w=static_cast<float>(width),h=static_cast<float>(height);
    for (std::uint32_t i=0;i<o.count;++i) {
        const auto& r=o.rects[i];
        if (r.color.alpha==0) continue;
        const float cx=(r.left+r.right)*.5F*w,cy=(r.top+r.bottom)*.5F*h;
        const float halfw=(r.right-r.left)*.5F*w,halfh=(r.bottom-r.top)*.5F*h;
        const float radius=2.F*r.corner_fraction*std::min(halfw,halfh);
        auto vertex=[&](float sx,float sy) {
            // One-pixel fringe allows analytic antialiasing without MSAA.
            const float x=sx*(halfw+1.F),y=sy*(halfh+1.F);
            return OverlayVertex{{2.F*(cx+x)/w-1.F,1.F-2.F*(cy+y)/h},
                {x,y},{halfw,halfh,radius},{r.color.red,r.color.green,r.color.blue,r.color.alpha}};
        };
        const auto tl=vertex(-1,-1),tr=vertex(1,-1),bl=vertex(-1,1),br=vertex(1,1);
        for (const auto& v:{tl,tr,bl,bl,tr,br}) mesh.vertices[mesh.count++]=v;
    }
    return mesh;
}
} // namespace vice::runtime
