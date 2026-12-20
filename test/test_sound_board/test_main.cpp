// The board's sound parts (D-77): the ES8311's register sequences, the speaker's one owner, the ring buffer
// between the sound task and the loop.

#include <unity.h>

#include <thread>
#include <vector>

#include <fakes/FakeI2cBus.h>
#include <board/Es8311.h>
#include <board/PinMap.h>
#include <board/SpeakerRoute.h>
#include <board/SpscRing.h>
#include <board/Xl9555.h>

using namespace board;

void setUp() {}
void tearDown() {}

namespace {
constexpr uint8_t kExpander = 0x20;

struct Rig {
  FakeI2cBus bus;
  Xl9555 expander{bus};
  SpeakerRoute route{expander};
  Rig() {
    bus.addChip(kExpander);
    expander.begin();
  }
  bool select() const { return expander.level(leg::kAudioSelect); }
  bool amplifier() const { return expander.level(leg::kAmplifier); }
};
}  // namespace

// ---- ES8311 -----------------------------------------------------------------------------------------------

void test_the_codec_starts_in_slave_mode_with_the_16_khz_dividers_and_both_paths_on() {
  FakeI2cBus bus;
  bus.addChip(kEs8311Address);
  Es8311 codec(bus);
  TEST_ASSERT_TRUE(codec.start());
  TEST_ASSERT_EQUAL_HEX8(0x80, bus.reg(kEs8311Address, 0x00));  // slave: the processor gives the clocks
  TEST_ASSERT_EQUAL_HEX8(0x3F, bus.reg(kEs8311Address, 0x01));  // all clocks on, from the MCLK pin
  TEST_ASSERT_EQUAL_HEX8(0x03, bus.reg(kEs8311Address, 0x06));  // BCLK = MCLK / 4
  TEST_ASSERT_EQUAL_HEX8(0xFF, bus.reg(kEs8311Address, 0x08));  // LRCK = MCLK / 256
  TEST_ASSERT_EQUAL_HEX8(0x0C, bus.reg(kEs8311Address, 0x09));  // 16-bit I2S into the DAC, not muted
  TEST_ASSERT_EQUAL_HEX8(0x0C, bus.reg(kEs8311Address, 0x0A));  // 16-bit I2S out of the ADC, not muted
  TEST_ASSERT_EQUAL_HEX8(0x1A, bus.reg(kEs8311Address, 0x14));  // the analog microphone with its amplifier
  TEST_ASSERT_EQUAL_HEX8(0xCB, bus.reg(kEs8311Address, 0x17));  // the microphone at +6 dB (measured, Es8311.cpp)
  TEST_ASSERT_EQUAL_HEX8(0xBF, bus.reg(kEs8311Address, 0x32));  // the speaker at 0 dB
}

void test_the_volume_register_follows_the_gain_in_half_decibels_and_stops_at_its_ends() {
  TEST_ASSERT_EQUAL_HEX8(0xBF, Es8311::volumeOf(0));
  TEST_ASSERT_EQUAL_HEX8(0xD7, Es8311::volumeOf(12));
  TEST_ASSERT_EQUAL_HEX8(0x8F, Es8311::volumeOf(-24));
  TEST_ASSERT_EQUAL_HEX8(0xFF, Es8311::volumeOf(32));
  TEST_ASSERT_EQUAL_HEX8(0xFF, Es8311::volumeOf(40));   // no wrap to silence above +32 dB
  TEST_ASSERT_EQUAL_HEX8(0x00, Es8311::volumeOf(-200));
}

void test_a_codec_that_does_not_answer_does_not_start() {
  FakeI2cBus bus;
  Es8311 codec(bus);
  TEST_ASSERT_FALSE(codec.start());
}

void test_a_refused_write_puts_the_codec_back_to_sleep() {
  FakeI2cBus bus;
  bus.addChip(kEs8311Address);
  bus.refuseRegisterWrite(kEs8311Address, 0x14);
  Es8311 codec(bus);
  TEST_ASSERT_FALSE(codec.start());
  TEST_ASSERT_EQUAL_HEX8(0x00, bus.reg(kEs8311Address, 0x32));  // the speaker silent
  TEST_ASSERT_EQUAL_HEX8(0xFC, bus.reg(kEs8311Address, 0x0D));  // the analog parts off
}

void test_standby_switches_the_paths_and_the_analog_parts_off() {
  FakeI2cBus bus;
  bus.addChip(kEs8311Address);
  Es8311 codec(bus);
  codec.start();
  codec.standby();
  TEST_ASSERT_EQUAL_HEX8(0x00, bus.reg(kEs8311Address, 0x32));
  TEST_ASSERT_EQUAL_HEX8(0x00, bus.reg(kEs8311Address, 0x17));
  TEST_ASSERT_EQUAL_HEX8(0xFF, bus.reg(kEs8311Address, 0x0E));
  TEST_ASSERT_EQUAL_HEX8(0xFC, bus.reg(kEs8311Address, 0x0D));
  TEST_ASSERT_EQUAL_HEX8(0x00, bus.reg(kEs8311Address, 0x01));  // the clocks off
}

// ---- the speaker's owner ----------------------------------------------------------------------------------

void test_the_codec_gets_the_speaker_when_no_call_has_it() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.route.codec(true));
  TEST_ASSERT_FALSE(rig.select());
  TEST_ASSERT_TRUE(rig.amplifier());
  TEST_ASSERT_TRUE(rig.route.codecHasIt());
  rig.route.codec(false);
  TEST_ASSERT_FALSE(rig.amplifier());
}

// The order of one loop pass: the modem takes the speaker for a call first, the recorder stops its playback after.
void test_a_playback_that_ends_after_a_call_took_the_speaker_leaves_the_call_audible() {
  Rig rig;
  rig.route.codec(true);
  rig.route.modem(true);
  TEST_ASSERT_TRUE(rig.select());
  TEST_ASSERT_TRUE(rig.amplifier());
  TEST_ASSERT_FALSE(rig.route.codecHasIt());
  rig.route.codec(false);   // the recorder's clean-up
  TEST_ASSERT_TRUE(rig.select());
  TEST_ASSERT_TRUE(rig.amplifier());
}

void test_the_codec_cannot_take_the_speaker_during_a_call() {
  Rig rig;
  rig.route.modem(true);
  rig.route.codec(true);
  TEST_ASSERT_TRUE(rig.select());
  TEST_ASSERT_FALSE(rig.route.codecHasIt());
}

void test_after_the_call_a_playback_still_running_gets_the_speaker_back() {
  Rig rig;
  rig.route.codec(true);
  rig.route.modem(true);
  rig.route.modem(false);
  TEST_ASSERT_FALSE(rig.select());
  TEST_ASSERT_TRUE(rig.amplifier());
  rig.route.codec(false);
  TEST_ASSERT_FALSE(rig.amplifier());
}

void test_without_the_codec_the_modem_switches_as_before() {
  Rig rig;
  rig.route.modem(true);
  TEST_ASSERT_TRUE(rig.select() && rig.amplifier());
  rig.route.modem(false);
  TEST_ASSERT_FALSE(rig.select() || rig.amplifier());
}

// ---- the ring buffer --------------------------------------------------------------------------------------

void test_the_ring_takes_what_fits_and_gives_back_in_order() {
  std::vector<int16_t> storage(8);
  SpscRing<int16_t> ring(storage.data(), storage.size());
  const int16_t in[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
  TEST_ASSERT_EQUAL(7, ring.push(in, 10));   // one place stays free
  int16_t out[10] = {};
  TEST_ASSERT_EQUAL(3, ring.pop(out, 3));
  TEST_ASSERT_EQUAL(1, out[0]);
  TEST_ASSERT_EQUAL(3, ring.push(in + 7, 3));  // around the end
  TEST_ASSERT_EQUAL(7, ring.pop(out, 10));
  for (int i = 0; i < 7; ++i) TEST_ASSERT_EQUAL(4 + i, out[i]);
  TEST_ASSERT_EQUAL(0, ring.pop(out, 10));
}

void test_a_writer_and_a_reader_on_two_threads_lose_nothing_and_keep_the_order() {
  std::vector<int32_t> storage(1024);
  SpscRing<int32_t> ring(storage.data(), storage.size());
  constexpr int32_t kCount = 200000;
  std::thread writer([&] {
    int32_t next = 0;
    while (next < kCount) {
      int32_t chunk[37];
      int n = 0;
      for (; n < 37 && next + n < kCount; ++n) chunk[n] = next + n;
      next += (int32_t)ring.push(chunk, n);
    }
  });
  int32_t expected = 0;
  bool inOrder = true;
  while (expected < kCount) {
    int32_t out[53];
    const size_t n = ring.pop(out, 53);
    for (size_t i = 0; i < n; ++i) inOrder = inOrder && out[i] == expected++;
  }
  writer.join();
  TEST_ASSERT_TRUE(inOrder);
  TEST_ASSERT_EQUAL(0, ring.size());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_codec_starts_in_slave_mode_with_the_16_khz_dividers_and_both_paths_on);
  RUN_TEST(test_the_volume_register_follows_the_gain_in_half_decibels_and_stops_at_its_ends);
  RUN_TEST(test_a_codec_that_does_not_answer_does_not_start);
  RUN_TEST(test_a_refused_write_puts_the_codec_back_to_sleep);
  RUN_TEST(test_standby_switches_the_paths_and_the_analog_parts_off);
  RUN_TEST(test_the_codec_gets_the_speaker_when_no_call_has_it);
  RUN_TEST(test_a_playback_that_ends_after_a_call_took_the_speaker_leaves_the_call_audible);
  RUN_TEST(test_the_codec_cannot_take_the_speaker_during_a_call);
  RUN_TEST(test_after_the_call_a_playback_still_running_gets_the_speaker_back);
  RUN_TEST(test_without_the_codec_the_modem_switches_as_before);
  RUN_TEST(test_the_ring_takes_what_fits_and_gives_back_in_order);
  RUN_TEST(test_a_writer_and_a_reader_on_two_threads_lose_nothing_and_keep_the_order);
  return UNITY_END();
}
