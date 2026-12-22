#pragma once

// Lines handed from one task to another without an allocation. The Wi-Fi stack reports sign-in and sign-out on
// a task of its own, and the log belongs to the loop (the card is written there, D-75); a report that called
// the log from the stack's task would race the loop on the card and on the log's buffers. So the stack's task
// writes a line here and the loop takes it out (device/Esp32WifiRadio.h).
//
// Fixed buffers, so the writer never allocates. A line longer than Width - 1 is cut. When the ring is full the
// newest line is dropped and counted, not the oldest: in a failure the first reports say most (the reason of
// the first sign-out), and the count says that more came.
//
// No lock of its own: the device holds a spinlock around each call, which a host test cannot have; the host
// tests call it from one thread.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace board {

template <size_t Lines, size_t Width>
class EventRing {
public:
  static_assert(Lines > 0 && Width > 1, "a ring holds at least one line of one character");

  void push(const char* line) {
    if (count_ == Lines) {
      ++dropped_;
      return;
    }
    char* slot = lines_[(first_ + count_) % Lines];
    size_t n = 0;
    while (n < Width - 1 && line[n] != '\0') ++n;
    std::memcpy(slot, line, n);
    slot[n] = '\0';
    ++count_;
  }

  // The oldest line, removed from the ring; false when it is empty.
  bool pop(char (&out)[Width]) {
    if (count_ == 0) return false;
    std::memcpy(out, lines_[first_], Width);
    first_ = (first_ + 1) % Lines;
    --count_;
    return true;
  }

  // How many lines were dropped since the last call.
  uint32_t takeDropped() {
    const uint32_t n = dropped_;
    dropped_ = 0;
    return n;
  }

private:
  char lines_[Lines][Width] = {};
  size_t first_ = 0;
  size_t count_ = 0;
  uint32_t dropped_ = 0;
};

}  // namespace board
