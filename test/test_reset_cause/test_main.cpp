// Why the processor started (D-76): every cause has a line of its own, and only a crash or the watchdog count as a
// failure of the firmware.

#include <unity.h>

#include <set>
#include <string>

#include <board/ResetCause.h>

using namespace board;

void setUp() {}
void tearDown() {}

namespace {
const ResetCause kAll[] = {ResetCause::PowerOn, ResetCause::Software, ResetCause::Crash,    ResetCause::Watchdog,
                           ResetCause::Brownout, ResetCause::Sleep,   ResetCause::External, ResetCause::Unknown};
}

void test_every_cause_has_a_line_of_its_own_that_starts_like_the_other_boot_lines() {
  std::set<std::string> lines;
  for (ResetCause cause : kAll) {
    const std::string line = resetCauseLine(cause);
    TEST_ASSERT_EQUAL_STRING_LEN("Boot: started ", line.c_str(), 14);
    lines.insert(line);
  }
  TEST_ASSERT_EQUAL(sizeof(kAll) / sizeof(kAll[0]), lines.size());
}

void test_only_a_crash_or_the_watchdog_is_a_failure_of_the_firmware() {
  for (ResetCause cause : kAll)
    TEST_ASSERT_EQUAL_MESSAGE(cause == ResetCause::Crash || cause == ResetCause::Watchdog, startedAfterFailure(cause),
                              resetCauseLine(cause).c_str());
}

void test_the_watchdog_line_names_its_time() {
  TEST_ASSERT_EQUAL_STRING("Boot: started after the watchdog: the loop hung for 30 s or an interrupt hung",
                           resetCauseLine(ResetCause::Watchdog).c_str());
}

void test_a_flat_battery_is_told_apart_from_a_crash() {
  TEST_ASSERT_EQUAL_STRING("Boot: started after the supply sagged too low (brownout)", resetCauseLine(ResetCause::Brownout).c_str());
  TEST_ASSERT_FALSE(startedAfterFailure(ResetCause::Brownout));
}

void test_the_watchdog_waits_longer_than_the_longest_known_pass() {
  TEST_ASSERT_TRUE(kLoopWatchdogSeconds > 11);   // the start of the motion page
  TEST_ASSERT_TRUE(kLoopWatchdogSeconds <= 60);  // a hung phone comes back within a minute, then about a minute to the network
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_every_cause_has_a_line_of_its_own_that_starts_like_the_other_boot_lines);
  RUN_TEST(test_only_a_crash_or_the_watchdog_is_a_failure_of_the_firmware);
  RUN_TEST(test_the_watchdog_line_names_its_time);
  RUN_TEST(test_a_flat_battery_is_told_apart_from_a_crash);
  RUN_TEST(test_the_watchdog_waits_longer_than_the_longest_known_pass);
  return UNITY_END();
}
