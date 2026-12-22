#include "Esp32Memory.h"

#include <esp_attr.h>
#include <esp_heap_caps.h>

namespace memory {
namespace {

// In DRAM and written by an IRAM function: the hook runs in whatever task failed to allocate, possibly with the
// flash cache off, so it touches nothing in flash or PSRAM. Here and not as statics in the header, where every
// file that includes it would count on its own copy. The count is added atomically (two tasks can fail at
// once); size and caps are the last failure's, and a torn pair only mixes two failures' figures in a log line.
DRAM_ATTR uint32_t failedCount = 0;
DRAM_ATTR volatile uint32_t failedLastSize = 0;
DRAM_ATTR volatile uint32_t failedLastCaps = 0;

IRAM_ATTR void onAllocationFailed(size_t size, uint32_t caps, const char* /*function*/) {
  __atomic_fetch_add(&failedCount, 1u, __ATOMIC_RELAXED);
  failedLastSize = (uint32_t)size;
  failedLastCaps = caps;
}

}  // namespace

void watchFailedAllocations() { heap_caps_register_failed_alloc_callback(onAllocationFailed); }

board::MemoryReading reading() {
  board::MemoryReading r;
  r.largestDma = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  r.failedCount = __atomic_load_n(&failedCount, __ATOMIC_RELAXED);
  r.lastFailedSize = failedLastSize;
  r.lastFailedCaps = failedLastCaps;
  return r;
}

}  // namespace memory
