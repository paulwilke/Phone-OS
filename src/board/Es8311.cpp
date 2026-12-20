#include "Es8311.h"

namespace board {

namespace {
struct Reg {
  uint8_t reg;
  uint8_t value;
};

// In this order: reset state, clocks, slave mode, analog references, the dividers for 16 kHz from MCLK 4.096 MHz,
// 16-bit I2S both ways, then the paths on (ADC volume +6 dB, power, analog microphone with PGA +30 dB, DAC).
// The ADC volume is +6 dB, not Espressif's 0 dB (D-78): at 0 dB, speech a hand away came out at a per-second RMS
// of 150 to 1300, its peaks per tenth of a second mostly 512 to 4095, about 20 dB under full scale (measured on
// the device on 2026-12-20). +6 dB clips only the loudest moments: one tenth of a second in two minutes had
// reached 31211. More would clip ordinary close speech.
constexpr Reg kStart[] = {
    {0x44, 0x08}, {0x44, 0x08},  // twice: the first write after power-up may not take (Espressif's codec driver)
    {0x01, 0x30}, {0x02, 0x00}, {0x03, 0x10}, {0x16, 0x24}, {0x04, 0x10}, {0x05, 0x00}, {0x0B, 0x00}, {0x0C, 0x00},
    {0x10, 0x1F}, {0x11, 0x7F}, {0x00, 0x80}, {0x01, 0x3F}, {0x13, 0x10}, {0x1B, 0x0A}, {0x1C, 0x6A},
    {0x02, 0x00}, {0x05, 0x00}, {0x03, 0x10}, {0x04, 0x10}, {0x07, 0x00}, {0x08, 0xFF}, {0x06, 0x03},
    {0x09, 0x0C}, {0x0A, 0x0C},
    {0x17, 0xCB}, {0x0E, 0x02}, {0x12, 0x00}, {0x14, 0x1A}, {0x0D, 0x01}, {0x15, 0x40}, {0x37, 0x08}, {0x45, 0x00},
    {0x32, 0xBF},
};

constexpr Reg kStandby[] = {
    {0x32, 0x00}, {0x17, 0x00}, {0x0E, 0xFF}, {0x12, 0x02}, {0x14, 0x00}, {0x0D, 0xFA}, {0x15, 0x00}, {0x02, 0x10},
    {0x00, 0x00}, {0x00, 0x1F}, {0x01, 0x30}, {0x01, 0x00}, {0x45, 0x00}, {0x0D, 0xFC}, {0x02, 0x00},
};
}  // namespace

bool Es8311::write(uint8_t reg, uint8_t value) {
  const uint8_t data[2] = {reg, value};
  return bus_.write(kEs8311Address, data, 2);
}

bool Es8311::start() {
  for (const Reg& r : kStart) {
    if (!write(r.reg, r.value)) {
      standby();
      return false;
    }
  }
  return true;
}

bool Es8311::setVolume(uint8_t level) { return write(0x32, level); }

uint8_t Es8311::volumeOf(int decibels) {
  const int level = 0xBF + 2 * decibels;   // 0.5 dB a step, 0xBF is 0 dB
  return (uint8_t)(level < 0 ? 0 : level > 0xFF ? 0xFF : level);
}

void Es8311::standby() {
  for (const Reg& r : kStandby) write(r.reg, r.value);  // each one even when one fails: as much as possible goes to sleep
}

}  // namespace board
