// The watch over the internal RAM the Wi-Fi driver sends from (D-88, open point 54): every five seconds, a line
// when the largest internal DMA block falls below 4096 and below 1700 bytes, once each until it is back above
// 8192 bytes, and a line whenever the count of failed allocations changed.

#include <unity.h>

#include <board/MemoryWatch.h>

using namespace board;

void setUp() {}
void tearDown() {}

namespace {

MemoryReading dma(uint32_t largest, uint32_t failed = 0, uint32_t size = 0, uint32_t caps = 0) {
  MemoryReading r;
  r.largestDma = largest;
  r.failedCount = failed;
  r.lastFailedSize = size;
  r.lastFailedCaps = caps;
  return r;
}

}  // namespace

void test_the_first_check_is_due_at_once_and_then_every_five_seconds() {
  MemoryWatch w;
  TEST_ASSERT_TRUE(w.due(0));
  w.check(0, dma(50000));
  TEST_ASSERT_FALSE(w.due(4999));
  TEST_ASSERT_TRUE(w.due(5000));
  w.check(5000, dma(50000));
  TEST_ASSERT_FALSE(w.due(9999));
  TEST_ASSERT_TRUE(w.due(10000));
}

void test_the_check_is_due_across_the_wrap_of_the_millisecond_counter() {
  MemoryWatch w;
  const uint32_t last = 0xFFFFFFFFu - 6000;   // the next five seconds end before the wrap, seven after it
  w.check(last, dma(50000));
  TEST_ASSERT_FALSE(w.due(last + 4999));
  TEST_ASSERT_TRUE(w.due(last + 5000));
  TEST_ASSERT_TRUE(w.due(last + 7000));       // past the wrap: a small number now
}

void test_plenty_of_memory_says_nothing() {
  MemoryWatch w;
  TEST_ASSERT_EQUAL_STRING("", w.check(0, dma(50000)).c_str());
  TEST_ASSERT_EQUAL_STRING("", w.check(5000, dma(4096)).c_str());   // the bound itself is not low
}

void test_low_and_too_low_are_told_once_each_on_the_way_down() {
  MemoryWatch w;
  TEST_ASSERT_EQUAL_STRING("Memory: the largest internal DMA block is 4095 bytes, low", w.check(0, dma(4095)).c_str());
  TEST_ASSERT_EQUAL_STRING("", w.check(5000, dma(3000)).c_str());
  TEST_ASSERT_EQUAL_STRING("", w.check(7500, dma(1700)).c_str());    // the bound itself is not too low
  TEST_ASSERT_EQUAL_STRING("Memory: the largest internal DMA block is 1524 bytes, too small for a full Wi-Fi frame",
                           w.check(10000, dma(1524)).c_str());
  TEST_ASSERT_EQUAL_STRING("", w.check(15000, dma(1000)).c_str());
  TEST_ASSERT_EQUAL_STRING("", w.check(20000, dma(3000)).c_str());   // better, not recovered: no line
  TEST_ASSERT_EQUAL_STRING("", w.check(25000, dma(1524)).c_str());   // and worse again: still no line
}

void test_a_fall_straight_below_1700_is_one_line() {
  MemoryWatch w;
  TEST_ASSERT_EQUAL_STRING("Memory: the largest internal DMA block is 1699 bytes, too small for a full Wi-Fi frame",
                           w.check(0, dma(1699)).c_str());
  TEST_ASSERT_EQUAL_STRING("", w.check(5000, dma(3000)).c_str());
}

void test_recovery_above_8192_is_told_and_rearms_the_warnings() {
  MemoryWatch w;
  w.check(0, dma(1524));
  TEST_ASSERT_EQUAL_STRING("", w.check(5000, dma(8191)).c_str());
  TEST_ASSERT_EQUAL_STRING("Memory: the largest internal DMA block is 8192 bytes again", w.check(10000, dma(8192)).c_str());
  TEST_ASSERT_EQUAL_STRING("", w.check(15000, dma(20000)).c_str());
  TEST_ASSERT_EQUAL_STRING("Memory: the largest internal DMA block is 3000 bytes, low", w.check(20000, dma(3000)).c_str());
}

void test_a_changed_count_of_failed_allocations_is_told_every_time() {
  MemoryWatch w;
  TEST_ASSERT_EQUAL_STRING("Memory: failed allocations since the start: 1, the last 1580 bytes with caps 0x80c",
                           w.check(0, dma(50000, 1, 1580, 0x80c)).c_str());
  TEST_ASSERT_EQUAL_STRING("", w.check(5000, dma(50000, 1, 1580, 0x80c)).c_str());
  TEST_ASSERT_EQUAL_STRING("Memory: failed allocations since the start: 4, the last 200 bytes with caps 0x80c",
                           w.check(10000, dma(50000, 4, 200, 0x80c)).c_str());
}

void test_a_fall_and_a_failure_in_one_check_are_one_line() {
  MemoryWatch w;
  TEST_ASSERT_EQUAL_STRING(
      "Memory: the largest internal DMA block is 1524 bytes, too small for a full Wi-Fi frame; "
      "failed allocations since the start: 2, the last 1580 bytes with caps 0x80c",
      w.check(0, dma(1524, 2, 1580, 0x80c)).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_first_check_is_due_at_once_and_then_every_five_seconds);
  RUN_TEST(test_the_check_is_due_across_the_wrap_of_the_millisecond_counter);
  RUN_TEST(test_plenty_of_memory_says_nothing);
  RUN_TEST(test_low_and_too_low_are_told_once_each_on_the_way_down);
  RUN_TEST(test_a_fall_straight_below_1700_is_one_line);
  RUN_TEST(test_recovery_above_8192_is_told_and_rearms_the_warnings);
  RUN_TEST(test_a_changed_count_of_failed_allocations_is_told_every_time);
  RUN_TEST(test_a_fall_and_a_failure_in_one_check_are_one_line);
  return UNITY_END();
}
