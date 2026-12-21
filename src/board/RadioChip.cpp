#include "RadioChip.h"

#include "PinMap.h"

namespace board {

void RadioChip::begin() {
  gpio_.setMode(pin::kRadioCs, Gpio::Mode::Output);
  gpio_.write(pin::kRadioCs, true);
  gpio_.setMode(pin::kRadioBusy, Gpio::Mode::Input);
}

bool RadioChip::waitReady() {
  for (uint32_t waited = 0; waited < kRadioReadyMs; ++waited) {
    if (!gpio_.read(pin::kRadioBusy)) return true;
    delay_.delayMs(1);
  }
  return !gpio_.read(pin::kRadioBusy);
}

bool RadioChip::sleep() {
  // Woken first: a chip that a reset of the processor alone left asleep keeps BUSY high and takes no command
  // until its chip select falls. An awake chip only sees the chip select go low and high again.
  if (!wake()) return false;
  const uint8_t command[] = {kSx1262SetSleep, kSx1262SleepColdStart};
  gpio_.write(pin::kRadioCs, false);
  spi_.write(command, sizeof(command));
  gpio_.write(pin::kRadioCs, true);
  delay_.delayMs(1);  // the chip needs 500 us after SetSleep before anything else
  return gpio_.read(pin::kRadioBusy);
}

bool RadioChip::wake() {
  gpio_.write(pin::kRadioCs, false);
  const bool ready = waitReady();
  gpio_.write(pin::kRadioCs, true);
  return ready;
}

}  // namespace board
