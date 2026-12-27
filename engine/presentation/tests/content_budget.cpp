#include "../src/content_budget.hpp"
#include <limits>

using vice::presentation::ContentBudget;
static_assert([] {
    ContentBudget budget;
    static_assert(ContentBudget::pcm_bytes == 96U * 1024U * 1024U);
    if (!budget.admit(true, ContentBudget::rig_bytes) || !budget.admit(false, ContentBudget::pcm_bytes)) return false;
    return !budget.admit(true, 1) && !budget.admit(false, 1) &&
           !budget.admit(false, std::numeric_limits<std::uintmax_t>::max()) && budget.files == 2;
}());
static_assert([] {
    ContentBudget budget;
    for (unsigned i = 0; i < 512; ++i)
        if (!budget.admit(i % 2 == 0, 1)) return false;
    return !budget.admit(false, 1) && !budget.admit(true, 1);
}());
int main() {}
