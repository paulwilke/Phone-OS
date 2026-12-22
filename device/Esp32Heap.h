#pragma once

// The memory the firmware has left, for log lines that look for a squeeze: the free heap and the largest block
// that can still be allocated in one piece (a fragmented heap fails big allocations while "free" looks fine).
//
// The first two figures count the 8 MB of PSRAM too, so they stay large while the internal RAM runs short. The
// Wi-Fi driver needs internal DMA-capable RAM for every frame it sends, so the internal figures follow: free now,
// the lowest it has been since the start, free and DMA-capable (the internal figure includes 8 KB of RTC memory
// that no DMA reaches), the largest block that is both, and the allocations that failed (Esp32Memory.h).

#include <esp_heap_caps.h>

#include <cstdio>
#include <string>

#include "Esp32Memory.h"

inline std::string heapSummary() {
  char text[160];
  std::snprintf(text, sizeof(text), "heap %u free, largest %u, internal %u free, min %u, dma %u free, largest dma %u, failed %u",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
                (unsigned)memory::reading().failedCount);
  return text;
}
