// The radio's airtime budget across its stops and starts (D-61, D-96): switching the radio off and on by hand in the
// emergency mode gives no new full budget.

#include <unity.h>

#include <board/AirtimeCarry.h>

using board::AirtimeCarry;

void setUp() {}
void tearDown() {}

namespace {
constexpr uint32_t kFull = 171428;  // an hour's share at factor 20, as device/MeshCoreRadio.cpp has it
constexpr uint32_t kFactor = 20;
}  // namespace

void test_the_first_start_has_the_full_budget() {
  AirtimeCarry carry(kFull, kFactor);
  TEST_ASSERT_EQUAL_UINT32(kFull, carry.atStart(5000));
}

void test_a_restart_of_the_radio_gives_no_new_budget() {
  AirtimeCarry carry(kFull, kFactor);
  carry.atStart(0);
  carry.seen(1000, 10000);
  TEST_ASSERT_EQUAL_UINT32(1000, carry.atStart(10010));
  // Again and again: nothing is gained by it.
  for (uint32_t t = 10011; t < 10021; ++t) TEST_ASSERT_LESS_OR_EQUAL_UINT32(1001, carry.atStart(t));
}

void test_the_budget_refills_while_the_radio_is_off() {
  AirtimeCarry carry(kFull, kFactor);
  carry.atStart(0);
  carry.seen(1000, 10000);
  TEST_ASSERT_EQUAL_UINT32(1000 + 100, carry.atStart(10000 + 21 * 100));
}

void test_the_refill_counts_from_the_last_sending_not_from_the_last_look() {
  AirtimeCarry carry(kFull, kFactor);
  carry.atStart(0);
  carry.seen(1000, 10000);
  carry.seen(1000, 20000);  // on, and silent
  carry.seen(1000, 31000);
  TEST_ASSERT_EQUAL_UINT32(1000 + 1000, carry.atStart(31000));
}

void test_the_budget_never_grows_past_the_full_one() {
  AirtimeCarry carry(kFull, kFactor);
  carry.atStart(0);
  carry.seen(0, 1000);
  TEST_ASSERT_EQUAL_UINT32(kFull, carry.atStart(1000 + 4000000));
}

void test_the_clock_running_over_does_not_disturb_it() {
  AirtimeCarry carry(kFull, kFactor);
  carry.atStart(0xFFFFFF00u);
  carry.seen(500, 0xFFFFFFF0u);
  TEST_ASSERT_EQUAL_UINT32(500 + 10, carry.atStart(0xFFFFFFF0u + 210));
}

void test_a_packet_cut_off_by_the_stop_is_paid_for() {
  AirtimeCarry carry(kFull, kFactor);
  carry.atStart(0);
  carry.seen(5000, 10000);
  carry.cut(1200);
  TEST_ASSERT_EQUAL_UINT32(3800, carry.atStart(10000));
  carry.cut(9000);
  TEST_ASSERT_EQUAL_UINT32(0, carry.atStart(10000));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_the_first_start_has_the_full_budget);
  RUN_TEST(test_a_restart_of_the_radio_gives_no_new_budget);
  RUN_TEST(test_the_budget_refills_while_the_radio_is_off);
  RUN_TEST(test_the_refill_counts_from_the_last_sending_not_from_the_last_look);
  RUN_TEST(test_the_budget_never_grows_past_the_full_one);
  RUN_TEST(test_the_clock_running_over_does_not_disturb_it);
  RUN_TEST(test_a_packet_cut_off_by_the_stop_is_paid_for);
  return UNITY_END();
}
