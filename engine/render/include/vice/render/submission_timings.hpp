#pragma once

#include <vice/render/rhi.hpp>
#include <array>
#include <cmath>

namespace vice::render {

// Backend holds its retirement lock around record/lookup. Monotonic IDs, no
// per-frame allocations, and wrapping never aliases another submission's time.
class SubmissionTimings {
public:
    static constexpr std::size_t capacity = 64;
    void record(SubmissionId id, double start, double end) noexcept {
        if (id == invalid_submission) return;
        auto& entry = entries_[id % capacity];
        entry = {};
        if (std::isfinite(start) && start > 0.0 && std::isfinite(end) && end >= start)
            entry = {id, end - start};
    }
    [[nodiscard]] std::optional<double> seconds(SubmissionId id) const noexcept {
        const auto& entry = entries_[id % capacity];
        if (id == invalid_submission || entry.id != id) return std::nullopt;
        return entry.seconds;
    }
private:
    struct Entry { SubmissionId id{}; double seconds{}; };
    std::array<Entry, capacity> entries_{};
};

} // namespace vice::render
