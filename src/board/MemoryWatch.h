#pragma once

// Watches the internal RAM that the Wi-Fi driver needs for every frame it sends (open point 54). The driver takes
// a buffer of about 1.6 KB per full frame from internal DMA-capable RAM and drops the frame without a word when
// it cannot get one; on 2026-12-22 the largest such block had fallen to 1,524 bytes while the parents' page
// stalled. A line when the largest block falls below 4096 bytes (low) and another when it falls below 1700 bytes
// (no full frame fits), once each until the block is back above 8192 bytes, which gets a line of its own; and a
// line whenever the count of failed allocations has changed. Edge-triggered so that a long squeeze is three
// lines, not one every five seconds.
//
// Pure logic: the caller reads the heap (device/Esp32Memory.h) only when `due`, and adds the heap figures to
// the line it gets.

#include <cstdint>
#include <cstdio>
#include <string>

namespace board {

struct MemoryReading {
  uint32_t largestDma = 0;      // largest free block that is internal and DMA-capable
  uint32_t failedCount = 0;     // allocations that failed since the start
  uint32_t lastFailedSize = 0;  // the last of them: bytes asked for
  uint32_t lastFailedCaps = 0;  // and the capabilities asked for (MALLOC_CAP_*)
};

class MemoryWatch {
public:
  static constexpr uint32_t kEveryMs = 5000;
  static constexpr uint32_t kLowBytes = 4096;
  static constexpr uint32_t kTooLowBytes = 1700;   // a full TCP segment needs a frame buffer of about 1.6 KB
  static constexpr uint32_t kRecoveredBytes = 8192;

  bool due(uint32_t nowMs) const { return !checked_ || nowMs - lastMs_ >= kEveryMs; }

  // The line to write ("Memory: ..."), or empty when nothing changed that is worth one.
  std::string check(uint32_t nowMs, const MemoryReading& r) {
    checked_ = true;
    lastMs_ = nowMs;
    std::string parts;
    const int level = r.largestDma < kTooLowBytes ? 2 : r.largestDma < kLowBytes ? 1 : 0;
    if (level > reported_) {
      parts = "the largest internal DMA block is " + std::to_string(r.largestDma) + " bytes, " +
              (level == 2 ? "too small for a full Wi-Fi frame" : "low");
      reported_ = level;
    } else if (reported_ > 0 && r.largestDma >= kRecoveredBytes) {
      parts = "the largest internal DMA block is " + std::to_string(r.largestDma) + " bytes again";
      reported_ = 0;
    }
    if (r.failedCount != failedCount_) {
      char caps[16];
      std::snprintf(caps, sizeof(caps), "0x%x", (unsigned)r.lastFailedCaps);
      if (!parts.empty()) parts += "; ";
      parts += "failed allocations since the start: " + std::to_string(r.failedCount) + ", the last " +
               std::to_string(r.lastFailedSize) + " bytes with caps " + caps;
      failedCount_ = r.failedCount;
    }
    return parts.empty() ? parts : "Memory: " + parts;
  }

private:
  bool checked_ = false;
  uint32_t lastMs_ = 0;
  int reported_ = 0;          // 0 fine, 1 low reported, 2 too low reported
  uint32_t failedCount_ = 0;
};

}  // namespace board
