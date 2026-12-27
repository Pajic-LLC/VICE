#include "directional_shadow_cache.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <tuple>
#include <vector>

namespace {
using Caster = vice::runtime::detail::DirectionalShadowCaster;
using Snapshot = vice::runtime::detail::DirectionalShadowSnapshot;

void check(bool value, const char* message) {
    if (!value) { std::fprintf(stderr, "%s\n", message); std::abort(); }
}
Caster caster(unsigned id, std::uint8_t members, bool masked = false) {
    Caster value{};
    value.geometry_fingerprint = id;
    value.index_count = id * 3U;
    value.cascades = members;
    if (masked) value.mask.emplace();
    return value;
}
// Reference uses separately materialized per-cascade draw streams. No production
// mask helper, cursor alignment or cache equality is used to form this oracle.
auto stream(const Snapshot& s, unsigned c) {
    using Row = std::tuple<vice::world::ResourceId, std::optional<vice::world::ResourceId>, std::array<float,16>,
                          std::uint64_t, std::uint32_t, std::uint64_t>;
    std::vector<Row> result;
    for (const auto& x : s.casters) {
        if (((x.cascades >> c) & 1U) == 0U) continue;
        result.emplace_back(x.mesh, x.mask, x.model, x.geometry_fingerprint, x.index_count,
                            x.mask ? s.texture_generation : 0U);
    }
    return result;
}
void compare(const Snapshot& before, const Snapshot& after) {
    const auto actual = before.dirty_cascades(after);
    for (unsigned i = 0; i < actual.size(); ++i) {
        const bool expected = !before.valid[i] || before.projections[i] != after.projections[i] ||
                              stream(before,i) != stream(after,i);
        check(actual[i] == expected, "cache disagrees with reference draw stream");
    }
}
using Tiles=vice::runtime::detail::ShadowTiles;
constexpr auto full_tiles=vice::runtime::detail::all_shadow_tiles;
using Depth=std::array<unsigned,32U*32U>;

void clear_depth(Depth& depth, Tiles mask) {
    for(unsigned y=0;y<32U;++y) for(unsigned x=0;x<32U;++x)
        if ((mask>>(8U*(y/4U)+x/4U))&1U) depth[y*32U+x]=65535U;
}
// Nonrectangular, overlapping cutout/opaque geometry within conservative tile
// coverage. The repair replay intentionally does not scissor triangle writes:
// LESS depth can never corrupt the already-correct depth in unmodified tiles.
void raster(Depth& depth, const Snapshot& s, unsigned c, Tiles submitted) {
    for(const auto& row:s.casters) {
        const auto coverage=row.tiles(c);
        if (!(coverage & submitted)) continue;
        for(unsigned y=0;y<32U;++y) for(unsigned x=0;x<32U;++x) {
            if (((coverage>>(8U*(y/4U)+x/4U))&1U)==0U) continue;
            const auto seed=row.geometry_fingerprint*73U+x*13U+y*71U;
            if (seed%5U==0U || (row.mask && (seed+s.texture_generation)%3U==0U)) continue;
            auto& z=depth[y*32U+x];
            z=std::min(z,static_cast<unsigned>(seed%58001U));
        }
    }
}
void test_repair_depth() {
    std::mt19937 random(861297U);
    for(unsigned trial=0;trial<512U;++trial) {
        Snapshot a{}; a.valid.fill(true);
        for(unsigned j=0;j<15U;++j) {
            auto g=caster(j+1U,static_cast<std::uint8_t>(random()%16U),j%3U==0U);
            for(auto& m:g.coverage) {
                const auto index=random()%64U;
                m=(Tiles{1}<<index)|(Tiles{1}<<((index+1)%64U));
            }
            a.casters.push_back(g);
        }
        auto b=a;
        auto& g=b.casters[random()%b.casters.size()];
        constexpr unsigned c=1U;
        switch(trial%7U) {
        case 0: ++g.geometry_fingerprint; break;
        case 1: g.coverage[c]=Tiles{1}<<(random()%64U); break;
        case 2: b.casters.erase(b.casters.begin()+3); break;
        case 3: ++b.texture_generation; break;
        case 4: b.casters.clear(); break;
        case 5: b.projections[c][0]=0.5F; break;
        default: g.cascades^=2U; break;
        }
        Depth actual{},wanted{};
        clear_depth(actual,full_tiles); raster(actual,a,c,full_tiles);
        const auto dirty=a.dirty_shadow_tiles(b)[c];
        clear_depth(actual,dirty); raster(actual,b,c,dirty);
        clear_depth(wanted,full_tiles); raster(wanted,b,c,full_tiles);
        check(actual==wanted,"partial clear/replay differs from full shadow depth");
    }
}
void test_projected_coverage() {
    using vice::runtime::detail::directional_shadow_tiles;
    auto proj=vice::math::identity(); auto model=vice::math::identity();
    proj(0,0)=0.07F; proj(0,1)=-.17F; proj(1,0)=.13F; proj(1,1)=.08F;
    const std::array sphere{1.F,2.F,-1.F,.8F};
    for(unsigned k=0;k<512U;++k) {
        model(0,1)=static_cast<float>(k%19U)*.1F;
        model(1,2)=-static_cast<float>(k%13U)*.14F;
        model(0,3)=-1.F+static_cast<float>(k%24U)*.11F;
        model(1,3)=.15F*static_cast<float>(k%14U);
        const auto mask=directional_shadow_tiles(proj,model,sphere,2048U);
        for(unsigned i=0;i<128U;++i) {
            const float x=std::cos(static_cast<float>(i)*2.4F);
            const float y=std::sin(static_cast<float>(i)*2.4F);
            const float z=static_cast<float>(i)/64.F-1.F;
            const float kxy=std::sqrt(1.F-z*z);
            const std::array local{sphere[0]+sphere[3]*x*kxy,sphere[1]+sphere[3]*y*kxy,sphere[2]+sphere[3]*z,1.F};
            std::array<float,4> world{},clip{};
            for(unsigned r=0;r<4;++r) for(unsigned t=0;t<4;++t) world[r]+=model(r,t)*local[t];
            for(unsigned r=0;r<4;++r) for(unsigned t=0;t<4;++t) clip[r]+=proj(r,t)*world[t];
            if(std::abs(clip[0])>=1.F || std::abs(clip[1])>=1.F) continue;
            const auto tx=std::min(7U,static_cast<unsigned>((1.F+clip[0])*4.F));
            const auto ty=std::min(7U,static_cast<unsigned>((1.F-clip[1])*4.F));
            check((mask & (Tiles{1}<<(8U*ty+tx)))!=0,"a sheared sphere point escaped tile admission");
        }
    }
    model(3,0)=1.F;
    check(directional_shadow_tiles(proj,model,sphere,2048U)==full_tiles,"perspective input fails open");
    model=vice::math::identity(); model(1,0)=std::numeric_limits<float>::quiet_NaN();
    check(directional_shadow_tiles(proj,model,sphere,2048U)==full_tiles,"nonfinite input fails open");
}

}
int main() {
    test_repair_depth();
    test_projected_coverage();
    Snapshot before{};
    before.valid.fill(true);
    before.casters = {caster(1, 1U),caster(2, 6U,true),caster(3, 8U),caster(4,0U)};
    auto after = before;
    after.casters[1].geometry_fingerprint++;
    check(before.dirty_cascades(after) == std::array{false,true,true,false}, "animate only contributing cascades");
    after = before;
    after.casters[1].cascades = 12U;
    check(before.dirty_cascades(after) == std::array{false,true,false,true}, "leaving and entering cascades invalidate both");
    after = before;
    after.texture_generation++;
    check(before.dirty_cascades(after) == std::array{false,true,true,false}, "masked residency is local");
    after = before;
    after.casters.erase(after.casters.begin()+3);
    check(before.dirty_cascades(after) == std::array{false,false,false,false}, "outside all cascades not a depth input");

    // Includes empty maps, overlapping caster sets, ordering changes, insertions,
    // removals, deformed geometry, masked residency and denied prior submissions.
    std::mt19937 rng(537U);
    for (unsigned k = 0; k < 8192U; ++k) {
        Snapshot a{};
        a.valid.fill(true);
        const auto count = static_cast<unsigned>(rng() % 17U);
        for (unsigned j = 0; j < count; ++j) {
            a.casters.push_back(caster(rng()%32U,static_cast<std::uint8_t>(rng()%16U),rng()%2U!=0U));
        }
        auto b = a;
        switch (rng()%9U) {
        case 0: b.casters.push_back(caster(91U,static_cast<std::uint8_t>(rng()%16U))); break;
        case 1: if(count) b.casters.erase(b.casters.begin()+static_cast<std::ptrdiff_t>(rng()%count)); break;
        case 2: if(count) ++b.casters[rng()%count].geometry_fingerprint; break;
        case 3: if(count) b.casters[rng()%count].cascades=static_cast<std::uint8_t>(rng()%16U); break;
        case 4: std::reverse(b.casters.begin(), b.casters.end()); break;
        case 5: if(count) ++b.casters[rng()%count].model[12]; break;
        case 6: ++b.texture_generation; break;
        case 7: ++b.projections[rng()%4U][12]; break;
        default: a.valid[rng()%4U]=false; break;
        }
        compare(a,b);
    }
    std::puts("PASS: 8192 ordered draw mutations, 512 exact tiled depth reconstructions, 65536 affine/sheared sphere samples");
}
