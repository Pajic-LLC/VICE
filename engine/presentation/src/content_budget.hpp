#pragma once
#include <cstdint>

namespace vice::presentation {
// Independent pools keep adding a soundtrack from consuming the character budget.
// Enumerating either type still counts against the shared file limit.
struct ContentBudget {
    static constexpr std::uintmax_t pool_bytes = 64U * 1024U * 1024U;
    std::uintmax_t rigs = 0, pcm = 0;
    unsigned files = 0;

    constexpr bool admit(bool is_rig, std::uintmax_t bytes) {
        auto &used = is_rig ? rigs : pcm;
        if (files >= 512 || bytes > pool_bytes - used) return false;
        ++files;
        used += bytes;
        return true;
    }
};
} // namespace vice::presentation
