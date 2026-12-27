#pragma once

#include <vice/math/math.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace vice::runtime::detail {
inline constexpr unsigned shadow_tiles_per_axis=8U;
using ShadowTiles=std::uint64_t;
inline constexpr ShadowTiles all_shadow_tiles=~ShadowTiles{0};

// Project the local bounding sphere directly through VP * model. Projecting
// each axis independently also bounds sheared transforms. Input matrices are
// orthographic/affine. An uncertain or ill-conditioned bound admits all tiles.
inline ShadowTiles directional_shadow_tiles(const math::Mat4& vp, const math::Mat4& model,
                                           const std::array<float,4>& sphere, unsigned map_size) noexcept {
    if (!map_size || !std::isfinite(sphere[3]) || sphere[3]<0.0F) return all_shadow_tiles;
    if (vp(3,0)!=0.0F || vp(3,1)!=0.0F || vp(3,2)!=0.0F || vp(3,3)!=1.0F ||
        model(3,0)!=0.0F || model(3,1)!=0.0F || model(3,2)!=0.0F || model(3,3)!=1.0F)
        return all_shadow_tiles;
    std::array<unsigned,2> low{}, high{};
    for (unsigned axis=0; axis<2U; ++axis) {
        double centre=static_cast<double>(vp(axis,3)), extent_squared=0.0, magnitude=std::abs(centre);
        for (unsigned k=0;k<3U;++k) {
            const double w=static_cast<double>(vp(axis,k));
            centre+=w*static_cast<double>(model(k,3));
            magnitude+=std::abs(w)*std::abs(static_cast<double>(model(k,3)));
        }
        for (unsigned col=0;col<3U;++col) {
            double composed=0.0, absolute_sum=0.0;
            for (unsigned k=0;k<3U;++k) {
                const double term=static_cast<double>(vp(axis,k))*model(k,col);
                composed+=term; absolute_sum+=std::abs(term);
            }
            centre+=composed*sphere[col];
            magnitude+=absolute_sum*(std::abs(static_cast<double>(sphere[col]))+sphere[3]);
            extent_squared+=composed*composed;
        }
        const double extent=std::sqrt(extent_squared)*sphere[3];
        // Allow float transform error, raster edge rules and the implementation's
        // subpixel coverage rounding. No receiver/filter expansion is required:
        // this bounds depth writes, not final shadow sampling.
        const double pad=32.0*std::numeric_limits<float>::epsilon()*(1.0+magnitude)+4.0/map_size;
        if (!std::isfinite(centre) || !std::isfinite(extent) || !std::isfinite(pad)) return all_shadow_tiles;
        if(axis==1U) centre=-centre; // top-left GPU scissor coordinates
        const auto tile=[](double ndc) {
            return static_cast<unsigned>(std::clamp(std::floor((ndc+1.0)*4.0),0.0,7.0));
        };
        low[axis]=tile(centre-extent-pad); high[axis]=tile(centre+extent+pad);
    }
    ShadowTiles mask=0U;
    for(unsigned y=low[1];y<=high[1];++y)
        for(unsigned x=low[0];x<=high[0];++x) mask|=ShadowTiles{1}<<(8U*y+x);
    return mask;
}
} // namespace vice::runtime::detail
