#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vice/render/dynamic_resolution.hpp>

namespace vice::runtime::experimental {

// Per skinned mesh, on one render queue, owned/mutated by its render thread.
// Storage for each slot remains owned by the caller until the last submission
// that references it retires. A unique reservation prevents stale
// commit/cancel. A refit or extra consumer using a stream must explicitly
// extend its lease.
class SkinStreamHistory {
public:
  static constexpr unsigned capacity = render::max_frames_in_flight + 1U;
  struct Pair {
    unsigned current{}, previous{};
    bool deform{};
    friend bool operator==(const Pair &, const Pair &) = default;
  };
  class Ticket {
  public:
    [[nodiscard]] Pair streams() const noexcept { return pair_; }

  private:
    friend class SkinStreamHistory;
    Ticket(const SkinStreamHistory *owner, std::uint64_t nonce, Pair p)
        : owner_(owner), nonce_(nonce), pair_(p) {}
    const SkinStreamHistory *owner_;
    std::uint64_t nonce_;
    Pair pair_;
  };
  class Receipt {
  public:
    [[nodiscard]] Pair streams() const noexcept { return pair_; }

  private:
    friend class SkinStreamHistory;
    Receipt(const SkinStreamHistory *owner, Pair pair,
            std::uint64_t current_generation, std::uint64_t previous_generation)
        : owner_(owner), pair_(pair), current_generation_(current_generation),
          previous_generation_(previous_generation) {}
    const SkinStreamHistory *owner_;
    Pair pair_;
    std::uint64_t current_generation_, previous_generation_;
  };
  SkinStreamHistory() = default;
  SkinStreamHistory(const SkinStreamHistory &) = delete;
  SkinStreamHistory &operator=(const SkinStreamHistory &) = delete;

  [[nodiscard]] std::optional<Ticket>
  reserve(render::SubmissionId completed, bool pose_changed,
          bool discontinuity = false) noexcept {
    if (pending_ || counter_ == UINT64_MAX)
      return std::nullopt;
    Pair p{};
    if (!pose_changed && !discontinuity && current_) {
      p = {*current_, *current_, false};
    } else {
      std::optional<unsigned> next;
      for (unsigned i = 0; i < capacity; ++i) {
        if ((!current_ || i != *current_) && last_use_[i] <= completed) {
          next = i;
          break;
        }
      }
      if (!next)
        return std::nullopt;
      p = {*next, current_ && !discontinuity ? *current_ : *next, true};
    }
    pending_ = ++counter_;
    return Ticket{this, pending_, p};
  }
  // Pass the actual accepted queue submission, never the CPU frame index.
  [[nodiscard]] std::optional<Receipt>
  publish(const Ticket &t, render::SubmissionId submission) noexcept {
    if (!owns(t) || submission == render::invalid_submission ||
        submission <= latest_)
      return std::nullopt;
    if (!extra_consumer_) {
      if (t.pair_.deform)
        generation_[t.pair_.current] = t.nonce_;
      current_ = t.pair_.current;
    }
    latest_ = submission;
    last_use_[t.pair_.current] = last_use_[t.pair_.previous] = submission;
    pending_ = 0;
    extra_consumer_ = false;
    return Receipt{this, t.pair_, generation_[t.pair_.current],
                   generation_[t.pair_.previous]};
  }
  [[nodiscard]] bool cancel(const Ticket &t) noexcept {
    if (!owns(t))
      return false;
    pending_ = 0;
    extra_consumer_ = false;
    return true;
  }
  // Reserve both inputs BEFORE encoding an extra same-queue consumer, then
  // publish its actual submission normally. No retention based on slot numbers
  // alone; a genuinely published receipt ceases to be valid after overwrite.
  [[nodiscard]] std::optional<Ticket>
  reserve_reader(const Receipt &frame) noexcept {
    if (frame.owner_ != this || pending_ || counter_ == UINT64_MAX ||
        generation_[frame.pair_.current] != frame.current_generation_ ||
        generation_[frame.pair_.previous] != frame.previous_generation_)
      return std::nullopt;
    pending_ = ++counter_;
    extra_consumer_ = true;
    return Ticket{
        this, pending_, {frame.pair_.current, frame.pair_.previous, false}};
  }

private:
  [[nodiscard]] bool owns(const Ticket &t) const noexcept {
    return pending_ && t.owner_ == this && pending_ == t.nonce_;
  }
  std::array<render::SubmissionId, capacity> last_use_{};
  std::array<std::uint64_t, capacity> generation_{};
  bool extra_consumer_{};
  std::optional<unsigned> current_{};
  std::uint64_t counter_{}, pending_{};
  render::SubmissionId latest_{};
};

} // namespace vice::runtime::experimental
