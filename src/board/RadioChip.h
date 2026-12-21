#pragma once

// The SX1262 radio on the shared SPI bus, kept powered and put to sleep while nothing uses it (D-79).
//
// Its supply is never switched off while the board runs. With the supply off, the chip select is still held
// high (SdCard holds all three high, so that nobody listens while the card is asked), and the chip takes power
// through that pin and the bus lines. Powered like that it put junk on MISO while the card answered: on the
// device on 2026-12-20, 68 of 9218 reads of 4 KB were refused with the radio's supply off and 0 of 4940 with it
// on (docs/hardware/hardware-lessons.md). Asleep, the chip leaves MISO alone and draws about 160 nA by its data
// sheet, against 0.6 mA in the standby it starts in.
//
// SetSleep (0x84) with the cold start (0x00): nothing is kept, and a radio driver that wakes the chip sets it up
// afresh. The chip takes a command only when its BUSY line is low, and BUSY is high while it sleeps, which is
// how sleep() knows that the command was taken. A falling edge of the chip select wakes it into standby.
//
// A reset of the processor alone (a crash, a restart, a flash over USB) leaves the expander and with it the
// radio's supply as they were, so the chip that the last start put to sleep is still asleep: BUSY is high, and
// begin() only holds the chip select high. sleep() therefore wakes the chip before the command.

#include <cstdint>

#include "Delay.h"
#include "Gpio.h"
#include "SpiPort.h"

namespace board {

constexpr uint8_t kSx1262SetSleep = 0x84;
constexpr uint8_t kSx1262SleepColdStart = 0x00;
// How long the chip may stay busy before a command, and how long it may take to wake: its data sheet names
// a few milliseconds for the start from cold.
constexpr uint32_t kRadioReadyMs = 20;

class RadioChip {
public:
  RadioChip(SpiPort& spi, Gpio& gpio, Delay& delay) : spi_(spi), gpio_(gpio), delay_(delay) {}

  // The chip select an output and high, BUSY an input.
  void begin();
  // Wakes the chip (which also waits until it is ready), sends SetSleep and checks that BUSY rose. False when
  // the chip stayed busy (nothing is sent then) or did not go to sleep.
  bool sleep();
  // A falling edge of the chip select; true when BUSY went low within kRadioReadyMs.
  bool wake();

private:
  bool waitReady();

  SpiPort& spi_;
  Gpio& gpio_;
  Delay& delay_;
};

}  // namespace board
