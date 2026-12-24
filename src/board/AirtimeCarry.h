#pragma once

// The airtime budget of the radio across its stops and starts (D-61, D-96). MeshCore keeps a bucket of sending time
// that refills at 1 / (1 + factor) of the time that passes, and fills it to the brim whenever the mesh starts. That
// was harmless while the radio started once per emergency. In the emergency mode a person switches it off and on by
// hand, and every start would give a full bucket again, past the limit of D-61.
//
// So the bucket is watched while the radio runs, and the next start begins with what was left plus what has been
// refilled since, on or off. A restart of the firmware forgets it, as it always did.
//
// Milliseconds of the 32-bit clock, which runs over after 49 days. A radio that is off for longer than that finds a
// bucket that is too empty at worst, never one that is too full.

#include <cstdint>

namespace board {

class AirtimeCarry {
public:
  // `fullMs` is the bucket's size, `factor` MeshCore's airtime factor (the bucket refills at 1 / (1 + factor)).
  AirtimeCarry(uint32_t fullMs, uint32_t factor) : full_(fullMs), factor_(factor), left_(fullMs) {}

  // On every pass while the radio runs: what MeshCore says is left. It counts the refill only when it sends, so the
  // time of the last change is what the refill is reckoned from.
  void seen(uint32_t leftMs, uint32_t nowMs) {
    if (known_ && leftMs == left_) return;
    known_ = true;
    left_ = leftMs;
    at_ = nowMs;
  }

  // The radio was stopped while a packet was on the air for `onAirMs`: MeshCore counts a packet when it is out, so
  // this one would be missing.
  void cut(uint32_t onAirMs) { left_ = left_ > onAirMs ? left_ - onAirMs : 0; }

  // The bucket a start may begin with, and from here on the one that is reckoned with.
  uint32_t atStart(uint32_t nowMs) {
    if (known_) {
      const uint64_t filled = static_cast<uint64_t>(left_) + (nowMs - at_) / (1 + factor_);
      left_ = filled < full_ ? static_cast<uint32_t>(filled) : full_;
    }
    known_ = true;
    at_ = nowMs;
    return left_;
  }

private:
  uint32_t full_;
  uint32_t factor_;
  uint32_t left_;
  uint32_t at_ = 0;
  bool known_ = false;
};

}  // namespace board
