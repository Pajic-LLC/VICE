#pragma once

#include <vice/platform/event.hpp>

#include <deque>
#include <utility>

namespace vice::runtime {

// Preserve platform ordering, including key/text and focus transitions. Only
// authored fixed-step hosts defer input. Window management remains immediate.
class GameplayInput {
public:
    void push(const platform::Event& event) { pending_.push_back(event); }

    template<class Sink>
    void deliver_through(core::TimePoint end, Sink&& deliver) {
        while (!pending_.empty() && pending_.front().timestamp <= end) {
            deliver(pending_.front());
            pending_.pop_front();
        }
    }

private:
    std::deque<platform::Event> pending_;
};

} // namespace vice::runtime
