#pragma once

// The SX1262 behind its SPI port: records every write with the levels of the chip selects at that moment, and
// raises its BUSY line when it takes SetSleep with its chip select low, as the real chip does while it sleeps. A
// falling chip select wakes it into standby (BUSY low). stuck() makes it a chip that takes no command and stays
// busy, as one without power would. startAsleep() is a chip that an earlier start put to sleep and that kept its
// supply through a reset of the processor alone.

#include <vector>

#include <board/PinMap.h>
#include <board/RadioChip.h>
#include <board/SpiPort.h>
#include <fakes/FakeGpio.h>

class FakeSx1262 : public SpiPort {
public:
  struct Write {
    std::vector<uint8_t> bytes;
    bool radioCsLow;
    bool otherCsHigh;  // the display's and the card's chip selects
  };

  explicit FakeSx1262(FakeGpio& gpio) : gpio_(gpio) {
    gpio_.setInput(board::pin::kRadioBusy, false);
    gpio_.onWrite([this](uint8_t pin, bool high) {
      if (pin == board::pin::kRadioCs && !high && asleep_) wakeUp();
    });
  }

  void write(const uint8_t* data, size_t len) override {
    Write w{std::vector<uint8_t>(data, data + len), !gpio_.level(board::pin::kRadioCs),
            gpio_.level(board::pin::kDisplayCs) && gpio_.level(board::pin::kSdCs)};
    writes_.push_back(w);
    if (!stuck_ && w.radioCsLow && len >= 1 && data[0] == board::kSx1262SetSleep) {
      asleep_ = true;
      gpio_.setInput(board::pin::kRadioBusy, true);
    }
  }

  // Busy for good: nothing is taken, nothing answers.
  void stuck() {
    stuck_ = true;
    gpio_.setInput(board::pin::kRadioBusy, true);
  }

  // Asleep before anything happened: BUSY high until the chip select falls.
  void startAsleep() {
    asleep_ = true;
    gpio_.setInput(board::pin::kRadioBusy, true);
  }

  bool asleep() const { return asleep_; }
  const std::vector<Write>& writes() const { return writes_; }

private:
  FakeGpio& gpio_;
  std::vector<Write> writes_;
  bool asleep_ = false;
  bool stuck_ = false;

  void wakeUp() {
    asleep_ = false;
    if (!stuck_) gpio_.setInput(board::pin::kRadioBusy, false);
  }
};
