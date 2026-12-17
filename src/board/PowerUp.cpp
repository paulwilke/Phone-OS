#include "PowerUp.h"

#include "PinMap.h"

#include <initializer_list>

namespace board {

namespace {
bool pulseReset(Xl9555& expander, Delay& delay, uint8_t leg) {
  if (!expander.set(leg, false)) return false;
  delay.delayMs(kResetLowMs);
  if (!expander.set(leg, true)) return false;
  delay.delayMs(kResetSettleMs);
  return true;
}
}  // namespace

PowerUpReport powerUp(Xl9555& expander, Gpio& gpio, Delay& delay) {
  PowerUpReport report;
  // One more try: after a flash on 2026-12-17 the expander was silent at start and a restart over the console
  // found it again, so a silent first probe does not mean a missing chip (issue 103).
  report.expanderTries = 1;
  report.expander = expander.begin();
  if (!report.expander) {
    delay.delayMs(kExpanderRetryMs);
    report.expanderTries = 2;
    report.expander = expander.begin();
  }

  gpio.setMode(pin::kFrontlight, Gpio::Mode::Output);
  gpio.write(pin::kFrontlight, false);

  if (report.expander) {
    // Both are attempted even when the first fails: a stuck touch chip must not keep the keyboard in reset.
    const bool touch = pulseReset(expander, delay, leg::kTouchReset);
    const bool keyboard = pulseReset(expander, delay, leg::kKeyboardReset);
    report.resets = touch && keyboard;
  }

  gpio.setMode(pin::kBootButton, Gpio::Mode::Input);
  gpio.setMode(pin::kSpiMiso, Gpio::Mode::InputPullUp);
  // The three lines that wake the processor from light sleep. The keyboard chip's interrupt is open-drain and
  // active low, and without a pull-up it read low all night (2026-10-14), as did the modem's ring line; a line
  // that is low before a sleep ends the sleep at once (decision D-34). The processor's own pull-ups hold them
  // high while nothing pulls, in light sleep too.
  for (uint8_t line : {pin::kKeyboardInterrupt, pin::kTouchInterrupt, pin::kModemRing})
    gpio.setMode(line, Gpio::Mode::InputPullUp);
  return report;
}

}  // namespace board
