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
}
int main() {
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
    std::puts("PASS exact per-cascade draw-stream invalidation (8192 mutation trials)");
}
