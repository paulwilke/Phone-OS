#pragma once

// The order in which the board is brought up. It is code and not a comment because the order matters and
// went wrong before: no expander, no supply for modem, radio, receiver and motor; reset lines that are not
// pulsed leave touch and keyboard in an unknown state.
//
//   1. the expander (direction, then the boot state: resets released, modem off); when it is silent, once
//      more after kExpanderRetryMs
//   2. the front light off, so the device starts dark
//   3. the touch reset: low for 20 ms, then released and 50 ms to settle
//   4. the keyboard reset: the same
//   5. the boot button as an input, the SPI's MISO with a pull-up so the shared bus does not float
//
// Without an expander only the pins of the processor are set; the chips behind it are then not touched
// and the caller says so.

#include "Delay.h"
#include "Gpio.h"
#include "Xl9555.h"

namespace board {

constexpr uint32_t kResetLowMs = 20;
constexpr uint32_t kResetSettleMs = 50;
// The pause before the second try of a silent expander (issue 103, D-75). Its cause is not known, so the
// length is not measured: long enough for a chip or a bus that is still settling after a reset, short enough
// not to matter in a start that takes seconds.
constexpr uint32_t kExpanderRetryMs = 100;

struct PowerUpReport {
  bool expander = false;      // the expander answered and took the boot state
  uint8_t expanderTries = 0;  // 1, or 2 when the first try was silent or refused
  bool resets = false;        // both resets were pulsed
  bool ok() const { return expander && resets; }
};

PowerUpReport powerUp(Xl9555& expander, Gpio& gpio, Delay& delay);

}  // namespace board
