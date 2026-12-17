// The low-voltage guard: a minute below the empty line on the battery, or a minute in standby below the reserve line
// (D-5, D-71), nothing else.

#include <unity.h>

#include <board/LowVoltageGuard.h>

using namespace board;

void setUp() {}
void tearDown() {}

namespace {
constexpr bool kBattery = true;
constexpr bool kCable = false;
constexpr bool kStandby = true;
constexpr bool kInUse = false;
}  // namespace

void test_a_minute_below_the_empty_line_on_the_battery_switches_off() {
  LowVoltageGuard g;
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(0, 3290, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(30000, 3280, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(59999, 3270, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::Empty == g.update(60000, 3270, kBattery, kInUse));
}

void test_a_dip_while_the_modem_sends_does_not() {
  LowVoltageGuard g;
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(0, 3250, kBattery, kInUse));      // a dip ...
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(5000, 3600, kBattery, kInUse));   // ... and the voltage is back
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(70000, 3250, kBattery, kInUse));  // a new dip, a long time later
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(100000, 3250, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::Empty == g.update(130000, 3250, kBattery, kInUse));
}

void test_the_empty_line_itself_is_not_below() {
  LowVoltageGuard g;
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(0, kLowVoltageMv, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(120000, kLowVoltageMv, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(121000, kLowVoltageMv - 1, kBattery, kInUse));
}

void test_a_cable_or_an_unknown_reading_starts_the_count_again() {
  LowVoltageGuard g;
  g.update(0, 3200, kBattery, kStandby);
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(50000, 3200, kCable, kStandby));  // the voltage is not the cell's
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(60000, 3200, kBattery, kStandby));  // counted from here
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(70000, 0, kBattery, kStandby));     // unknown
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(80000, 3200, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(139999, 3200, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::Empty == g.update(140000, 3200, kBattery, kStandby));
}

void test_the_millisecond_counter_wrapping_is_no_problem() {
  LowVoltageGuard g;
  const uint32_t start = 0xFFFFFFFFu - 10000u;
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(start, 3200, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(start + 59999u, 3200, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::Empty == g.update(start + 60000u, 3200, kBattery, kInUse));
}

// D-71: in standby the device goes off at the reserve line and keeps the rest for one more start.
void test_a_minute_in_standby_below_the_reserve_line_switches_off() {
  LowVoltageGuard g;
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(0, kReserveMv - 1, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(59999, kReserveMv - 5, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::Reserve == g.update(60000, kReserveMv - 5, kBattery, kStandby));
}

// The start after such a switch-off: the person uses the reserve, down to the empty line.
void test_a_device_in_use_runs_on_below_the_reserve_line_to_the_empty_line() {
  LowVoltageGuard g;
  for (uint32_t t = 0; t <= 600000; t += 5000)
    TEST_ASSERT_TRUE(SwitchOff::None == g.update(t, 3350, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(605000, 3299, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::Empty == g.update(665000, 3299, kBattery, kInUse));
}

// Use for a moment (a key, a message going out) starts the reserve's minute again; left alone, it goes off again.
void test_any_use_starts_the_reserve_count_again() {
  LowVoltageGuard g;
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(0, 3400, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(55000, 3400, kBattery, kInUse));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(60000, 3400, kBattery, kStandby));    // counted from here
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(119999, 3400, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::Reserve == g.update(120000, 3400, kBattery, kStandby));
}

void test_the_reserve_line_itself_is_not_below_and_a_cable_cancels_it() {
  LowVoltageGuard g;
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(0, kReserveMv, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(120000, kReserveMv, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(125000, kReserveMv - 1, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(180000, kReserveMv - 1, kCable, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(185000, kReserveMv - 1, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::Reserve == g.update(245000, kReserveMv - 1, kBattery, kStandby));
}

// Below both lines in standby the cell is empty, and the picture should say so.
void test_the_empty_line_wins_over_the_reserve() {
  LowVoltageGuard g;
  TEST_ASSERT_TRUE(SwitchOff::None == g.update(0, 3290, kBattery, kStandby));
  TEST_ASSERT_TRUE(SwitchOff::Empty == g.update(60000, 3290, kBattery, kStandby));
}

void test_the_lines_are_the_marks_of_the_cell() {
  TEST_ASSERT_EQUAL(3300, kLowVoltageMv);
  TEST_ASSERT_EQUAL(3300, kBatteryEmptyMv);
  TEST_ASSERT_EQUAL(3450, kReserveMv);
  TEST_ASSERT_TRUE(kReserveMv > kLowVoltageMv);
}

void test_the_picture_says_why_it_switches_off() {
  TEST_ASSERT_EQUAL_STRING("power.battery-empty", switchOffWordKey(SwitchOff::Empty));
  TEST_ASSERT_EQUAL_STRING("power.battery-reserve", switchOffWordKey(SwitchOff::Reserve));
  TEST_ASSERT_EQUAL_STRING("power.switched-off", switchOffWordKey(SwitchOff::None));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_minute_below_the_empty_line_on_the_battery_switches_off);
  RUN_TEST(test_a_dip_while_the_modem_sends_does_not);
  RUN_TEST(test_the_empty_line_itself_is_not_below);
  RUN_TEST(test_a_cable_or_an_unknown_reading_starts_the_count_again);
  RUN_TEST(test_the_millisecond_counter_wrapping_is_no_problem);
  RUN_TEST(test_a_minute_in_standby_below_the_reserve_line_switches_off);
  RUN_TEST(test_a_device_in_use_runs_on_below_the_reserve_line_to_the_empty_line);
  RUN_TEST(test_any_use_starts_the_reserve_count_again);
  RUN_TEST(test_the_reserve_line_itself_is_not_below_and_a_cable_cancels_it);
  RUN_TEST(test_the_empty_line_wins_over_the_reserve);
  RUN_TEST(test_the_lines_are_the_marks_of_the_cell);
  RUN_TEST(test_the_picture_says_why_it_switches_off);
  return UNITY_END();
}
