#pragma once

// A count of the heap allocations that failed, with the size and capabilities of the last one, for the
// "Memory:" lines (open point 54). The SDK says nothing useful when an allocation fails: its log is at error level
// only and goes to the console, and the Wi-Fi driver drops a frame whose buffer it cannot get without any word.
// On 2026-12-22 that is the best explanation of the page that stalled while the link read "connected"; this
// counter turns it from an inference into a reading (size about 1.6 KB or less, caps 0x80c: internal, DMA, 8-bit).

#include <cstdint>

#include <board/MemoryWatch.h>

namespace memory {

// Registers the hook that counts failures. Once, early in setup().
void watchFailedAllocations();

// The largest internal DMA-capable block and the failures so far, for board::MemoryWatch.
board::MemoryReading reading();

}  // namespace memory
