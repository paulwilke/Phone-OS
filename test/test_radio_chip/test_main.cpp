// The SX1262 kept powered and asleep (D-79): SetSleep only to a chip that is ready, with only its own chip select
// low, confirmed by its BUSY line; waking by the chip select's falling edge.

#include <unity.h>

#include <board/PinMap.h>
#include <board/RadioChip.h>
#include <fakes/FakeDelay.h>
#include <fakes/FakeGpio.h>
#include <fakes/FakeSx1262.h>

using namespace board;

void setUp() {}
void tearDown() {}

struct Rig {
  FakeDelay delay;
  FakeGpio gpio{&delay};
  FakeSx1262 chip{gpio};
  RadioChip radio{chip, gpio, delay};
  Rig() {
    gpio.write(pin::kDisplayCs, true);  // as the display and the card leave theirs
    gpio.write(pin::kSdCs, true);
    radio.begin();
  }
};

void test_begin_releases_the_chip_select_and_reads_busy() {
  Rig r;
  TEST_ASSERT_TRUE(r.gpio.mode(pin::kRadioCs) == Gpio::Mode::Output);
  TEST_ASSERT_TRUE(r.gpio.level(pin::kRadioCs));
  TEST_ASSERT_TRUE(r.gpio.mode(pin::kRadioBusy) == Gpio::Mode::Input);
}

void test_sleep_sends_set_sleep_with_a_cold_start_while_only_the_radio_is_selected() {
  Rig r;
  TEST_ASSERT_TRUE(r.radio.sleep());
  TEST_ASSERT_TRUE(r.chip.asleep());
  TEST_ASSERT_EQUAL(1, r.chip.writes().size());
  const FakeSx1262::Write& w = r.chip.writes()[0];
  TEST_ASSERT_EQUAL(2, w.bytes.size());
  TEST_ASSERT_EQUAL_HEX8(0x84, w.bytes[0]);
  TEST_ASSERT_EQUAL_HEX8(0x00, w.bytes[1]);
  TEST_ASSERT_TRUE(w.radioCsLow);
  TEST_ASSERT_TRUE(w.otherCsHigh);
  TEST_ASSERT_TRUE(r.gpio.level(pin::kRadioCs));
}

// A delay after which BUSY falls: a chip still starting when its rail came on.
struct BusyFor : Delay {
  FakeGpio& gpio;
  uint32_t busyMs;
  uint32_t elapsedMs = 0;
  bool started = false;
  BusyFor(FakeGpio& g, uint32_t ms) : gpio(g), busyMs(ms) { gpio.setInput(pin::kRadioBusy, true); }
  void delayMs(uint32_t ms) override {
    elapsedMs += ms;
    if (!started && elapsedMs >= busyMs) {  // once: afterwards BUSY is the chip's again
      started = true;
      gpio.setInput(pin::kRadioBusy, false);
    }
  }
  void delayUs(uint32_t) override {}
};

void test_a_chip_that_is_busy_for_a_moment_is_waited_for_before_the_command() {
  Rig r;
  BusyFor delay(r.gpio, 5);
  RadioChip radio(r.chip, r.gpio, delay);
  TEST_ASSERT_TRUE(radio.sleep());
  TEST_ASSERT_TRUE(r.chip.asleep());
  TEST_ASSERT_EQUAL(1, r.chip.writes().size());
  TEST_ASSERT_EQUAL(5 + 1, delay.elapsedMs);  // five polls, then the pause after SetSleep
}

// A reset of the processor alone keeps the radio's supply: the chip the last start put to sleep is still
// asleep, BUSY high, and only a falling chip select wakes it.
void test_a_chip_still_asleep_from_the_last_start_is_woken_and_put_to_sleep_again() {
  Rig r;
  r.chip.startAsleep();
  const uint32_t before = r.delay.elapsedMs();
  TEST_ASSERT_TRUE(r.radio.sleep());
  TEST_ASSERT_TRUE(r.chip.asleep());
  TEST_ASSERT_EQUAL(1, r.chip.writes().size());
  TEST_ASSERT_EQUAL_HEX8(0x84, r.chip.writes()[0].bytes[0]);
  TEST_ASSERT_EQUAL(1, r.delay.elapsedMs() - before);  // no wait for a chip that does not answer
  TEST_ASSERT_TRUE(r.gpio.level(pin::kRadioCs));
}

void test_a_chip_that_stays_busy_is_sent_nothing_and_the_wait_ends() {
  Rig r;
  r.chip.stuck();
  const uint32_t before = r.delay.elapsedMs();
  TEST_ASSERT_FALSE(r.radio.sleep());
  TEST_ASSERT_EQUAL(0, r.chip.writes().size());
  TEST_ASSERT_EQUAL(kRadioReadyMs, r.delay.elapsedMs() - before);
}

void test_a_chip_that_takes_the_command_but_does_not_sleep_is_reported() {
  Rig r;
  // A chip that answers nothing on BUSY after the command: SetSleep was not taken.
  struct Deaf : SpiPort {
    int writes = 0;
    void write(const uint8_t*, size_t) override { ++writes; }
  } deaf;
  RadioChip radio(deaf, r.gpio, r.delay);
  TEST_ASSERT_FALSE(radio.sleep());
  TEST_ASSERT_EQUAL(1, deaf.writes);
}

void test_wake_pulls_the_chip_select_low_and_waits_for_standby() {
  Rig r;
  TEST_ASSERT_TRUE(r.radio.sleep());
  TEST_ASSERT_TRUE(r.radio.wake());
  TEST_ASSERT_FALSE(r.chip.asleep());
  TEST_ASSERT_TRUE(r.gpio.level(pin::kRadioCs));
  // The falling edge and the release, in this order, after the command's own pair.
  const auto& ev = r.gpio.events();
  TEST_ASSERT_TRUE(ev.size() >= 2);
  TEST_ASSERT_EQUAL(pin::kRadioCs, ev[ev.size() - 2].pin);
  TEST_ASSERT_FALSE(ev[ev.size() - 2].high);
  TEST_ASSERT_TRUE(ev.back().high);
}

void test_a_chip_that_does_not_wake_is_reported() {
  Rig r;
  TEST_ASSERT_TRUE(r.radio.sleep());
  r.chip.stuck();
  TEST_ASSERT_FALSE(r.radio.wake());
  TEST_ASSERT_TRUE(r.gpio.level(pin::kRadioCs));  // released all the same
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_begin_releases_the_chip_select_and_reads_busy);
  RUN_TEST(test_sleep_sends_set_sleep_with_a_cold_start_while_only_the_radio_is_selected);
  RUN_TEST(test_a_chip_that_is_busy_for_a_moment_is_waited_for_before_the_command);
  RUN_TEST(test_a_chip_still_asleep_from_the_last_start_is_woken_and_put_to_sleep_again);
  RUN_TEST(test_a_chip_that_stays_busy_is_sent_nothing_and_the_wait_ends);
  RUN_TEST(test_a_chip_that_takes_the_command_but_does_not_sleep_is_reported);
  RUN_TEST(test_wake_pulls_the_chip_select_low_and_waits_for_standby);
  RUN_TEST(test_a_chip_that_does_not_wake_is_reported);
  return UNITY_END();
}
