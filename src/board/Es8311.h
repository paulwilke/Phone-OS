#pragma once

// The ES8311 audio codec (I2C 0x18) of the T-Deck Pro MAX, for the voice recorder (D-77).
//
// The register values follow Espressif's esp_codec_dev driver (Apache-2.0) for a slave codec with an analog
// microphone and MCLK from the processor at 256 times the sample rate; they were heard and measured on the
// device on 2026-12-17: a 1 kHz tone from the speaker came back through the microphone at 4247 RMS against 56
// in the quiet, 70 % of it at 1 kHz. The clock dividers are those for 16 kHz, the only rate used.
//
// The codec hangs on 3.3 V all the time: standby() puts it to sleep by register, or it draws current for nothing.

#include <cstdint>

#include "I2cBus.h"

namespace board {

constexpr uint8_t kEs8311Address = 0x18;
constexpr uint32_t kEs8311SampleRate = 16000;

class Es8311 {
public:
  explicit Es8311(I2cBus& bus) : bus_(bus) {}

  // Wakes the codec with the microphone and the speaker path both on; the clocks must already run (MCLK, BCLK,
  // LRCK), or the codec does not lock. False when it refused a write; it is put back to sleep then.
  bool start();
  // The speaker's volume, 0 (silent) to 255 (+32 dB; 191 is 0 dB).
  bool setVolume(uint8_t level);
  // The volume register for a gain in dB, -95.5 to +32 in steps of 0.5 dB; outside that, the nearest end.
  static uint8_t volumeOf(int decibels);
  // Back to sleep: both paths and the analog parts off.
  void standby();

private:
  bool write(uint8_t reg, uint8_t value);

  I2cBus& bus_;
};

}  // namespace board
