#pragma once

// The memory the firmware has left, for log lines that look for a squeeze: the free heap and the largest block
// that can still be allocated in one piece (a fragmented heap fails big allocations while "free" looks fine).
//
// The first two figures count the 8 MB of PSRAM too, so they stay large while the internal RAM runs short. The
// Wi-Fi driver and lwIP need internal RAM for what the radio's DMA touches, so the internal figures follow: free
// now, the lowest it has been since the start, and the largest block that is both internal and DMA-capable.

#include <esp_heap_caps.h>

#include <cstdio>
#include <string>

inline std::string heapSummary() {
  char text[128];
  std::snprintf(text, sizeof(text), "heap %u free, largest %u, internal %u free, min %u, largest dma %u",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
  return text;
}
