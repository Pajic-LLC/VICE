#include "../src/content_budget.hpp"
#include <limits>

using vice::presentation::ContentBudget;
static_assert([] {
    ContentBudget budget;
    const auto max = ContentBudget::pool_bytes;
    if (!budget.admit(true, max) || !budget.admit(false, max)) return false;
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
