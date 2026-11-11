// Mailbox<T>: latest-value hand-off from one writer to one reader (a triple buffer).
// Contract: the reader always sees a complete value, never a mix of two writes; intermediate values may be
// skipped. Exactly one thread publishes and exactly one thread fetches.
// Thread-safety: wait-free for both sides. Real-time safe if T's copy assignment is (use trivially
// copyable or fixed-size T on real-time paths).
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace huysync::util {

template <typename T>
class Mailbox {
 public:
  explicit Mailbox(const T& initial = T{}) : slots_{initial, initial, initial} {}
  Mailbox(const Mailbox&) = delete;
  Mailbox& operator=(const Mailbox&) = delete;

  // HUYSYNC_RT (writer side)
  void publish(const T& value) noexcept(std::is_nothrow_copy_assignable_v<T>) {
    slots_[back_] = value;
    const std::uint8_t prev =
        middle_.exchange(static_cast<std::uint8_t>(back_ | kDirty), std::memory_order_acq_rel);
    back_ = static_cast<std::uint8_t>(prev & kIndexMask);
  }

  // HUYSYNC_RT (reader side). Returns true and updates current() if a new value was published.
  bool fetch() noexcept {
    if ((middle_.load(std::memory_order_relaxed) & kDirty) == 0) return false;
    const std::uint8_t prev = middle_.exchange(front_, std::memory_order_acq_rel);
    front_ = static_cast<std::uint8_t>(prev & kIndexMask);
    return true;
  }

  // The value most recently fetched by the reader.
  [[nodiscard]] const T& current() const noexcept { return slots_[front_]; }

 private:
  static constexpr std::uint8_t kDirty = 0x4;
  static constexpr std::uint8_t kIndexMask = 0x3;
  std::array<T, 3> slots_;
  std::uint8_t back_ = 0;   // writer-owned
  std::uint8_t front_ = 1;  // reader-owned
  std::atomic<std::uint8_t> middle_{2};
};

}  // namespace huysync::util
