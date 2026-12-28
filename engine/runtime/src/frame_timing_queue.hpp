#pragma once

#include <vice/render/dynamic_resolution.hpp>
#include <vice/render/rhi.hpp>
#include <array>
#include <utility>

namespace vice::runtime::detail {

// Keep the CPU frame metadata with its own scene submission until retirement.
// No observations of the device-wide total and no waits. A backend that fails to
// retire work cannot grow this queue or cause an invented measurement.
template<class Row>
class FrameTimingQueue {
public:
    static constexpr std::size_t capacity = render::max_frames_in_flight + 1U;

    template<class Emit>
    void push(Row row, Emit&& emit) {
        if (size_ == capacity) {
            emit(rows_[first_], std::optional<double>{});
            pop();
        }
        rows_[(first_ + size_) % capacity] = std::move(row);
        ++size_;
    }

    template<class Lookup, class Emit>
    void poll(render::SubmissionId completed, Lookup&& seconds, Emit&& emit, bool finish = false) {
        while (size_ != 0U) {
            const auto& row = rows_[first_];
            const auto id = row.submission;
            if (id > completed && !finish) break;
            const auto time = id != render::invalid_submission && id <= completed
                ? seconds(id) : std::optional<double>{};
            emit(row, time);
            pop();
        }
    }
private:
    void pop() { first_ = (first_ + 1U) % capacity; --size_; }
    std::array<Row, capacity> rows_{};
    std::size_t first_{}, size_{};
};

} // namespace vice::runtime::detail
