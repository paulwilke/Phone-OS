#pragma once

// The touch chip at 0x1A and the three keys under the screen, which are keys of the same chip.
//
// **Which chip sits there is checked, not assumed.** The wiki and the pin list name a CST328 (family
// cst3xx); what is fitted is a CST66xx. It answers on 0x1A, acknowledges every command and returns
// obligingly seven bytes, but they are its program memory, recognisable as machine code. The families
// differ in the length of their register addresses (cst3xx two bytes, cst66xx four) and of their reports
// (seven and nine bytes), so a driver for the wrong one reads nonsense. This driver asks the chip for its
// identity first and reports a family it does not speak as unknown instead of interpreting it.
//
// A report is read from 0xD0070000 (nine bytes):
//
//   buf[0..1]  checksum: 0x55 plus the sum of the bytes from buf[4]
//   buf[2]     kind: 0xFF position or key, 0xF0 gesture
//   buf[3]     low nibble: number of fingers, high nibble: number of sensor keys
//   buf[4..8]  one message of five bytes. **Keys come before fingers.**
//
// A finger message: x = buf[4] + ((buf[7] & 0x0F) << 8), y = buf[5] + ((buf[7] & 0xF0) << 4), pressure
// buf[6], buf[8] low nibble the finger number and high nibble the event (0 = lifted). The resolution is
// 240 by 320, which is the display's own coordinate system: nothing is converted or mirrored.
// A key message: buf[8] low nibble the key number (0 left, 1 middle, 2 right), high nibble non-zero when
// pressed. The keys are only reported when the chip is in its normal mode (see begin()).
//
// Only one finger and no gestures are evaluated; with nine bytes read there is exactly one message.

#include <cstddef>
#include <cstdint>

#include "../ui/Input.h"
#include "Delay.h"
#include "I2cBus.h"
#include "Xl9555.h"

namespace board {

namespace cst66xx {

constexpr uint8_t kKeyCount = 3;

struct Report {
  uint8_t kind = 0;
  uint8_t fingers = 0;
  uint8_t keys = 0;
  bool checksumOk = false;  // checkable only when exactly one message is present

  bool hasPosition = false;  // the first message is a finger
  int x = 0;
  int y = 0;
  bool down = false;  // the event nibble is not zero: the finger is on the screen

  bool hasKey = false;  // the first message is a sensor key
  uint8_t keyId = 0;
  bool keyPressed = false;
};

uint16_t checksum(const uint8_t* data, size_t len);
Report parseReport(const uint8_t* buf, size_t len);

}  // namespace cst66xx

class Cst66xxTouch {
public:
  Cst66xxTouch(I2cBus& bus, Delay& delay) : bus_(bus), delay_(delay) {}

  // Asks the chip who it is (up to five tries, taking it out of its boot loader between them) and puts it
  // into its normal mode. False when nothing answers or the family is not CST66xx; the chip is then not
  // read at all.
  bool begin();
  bool ready() const { return ready_; }
  // What the chip said about its coordinate space; 0 until begin() succeeded.
  uint16_t resolutionX() const { return resX_; }
  uint16_t resolutionY() const { return resY_; }

  // Reads one report and acknowledges it (otherwise the chip repeats it). False when the bus failed.
  bool poll(cst66xx::Report& out);

private:
  bool command(uint32_t reg);
  bool readAt(uint32_t reg, uint8_t* out, size_t len);

  I2cBus& bus_;
  Delay& delay_;
  bool ready_ = false;
  uint16_t resX_ = 0;
  uint16_t resY_ = 0;
};

// Brings back a touch chip that did not answer at start (issue 122, decision D-85). On 2 of 39 starts the
// chip was not found, once right after a restart by the firmware, and the next restart found it: the chip
// was there, only not ready at that moment, and with nobody asking again the screen stayed dead, a call
// started by mistake could not be ended.
//
// start() makes the first try. When it fails, the loop calls service() at every pass and the chip is tried
// again every kFastEveryMs for the first kFastForMs after the start, then every kSlowEveryMs for as long as
// the device runs: a chip that is really missing costs one short try every half minute, and one that comes
// back late is not given up. A try is begin() and, when it fails, the reset pulse: about 100 ms on a chip
// that answers with nonsense (five identify reads 10 ms apart), about 20 ms on one that is silent,
// and on a bus that hangs about 1.2 s, bounded by the 50 ms timeout of each transfer. The loop's watchdog
// (30 s) is far, and only the pass that holds a try is that much longer.
//
// After a failed try the chip's reset line (expander leg 7) is held low for kResetLowMs and released. The
// pulse is meant for a chip stuck in a bad state, not for one that is late: powerUp() resets it seconds
// before start() asks, and on the two starts it still did not answer. It comes after the try, not before
// it, so the chip has the whole pause until the next try to start its firmware out of the reset, and the
// try that finds the chip is never followed by one. Without an expander only begin() is tried.
class TouchRecovery {
public:
  static constexpr uint32_t kFastEveryMs = 2000;
  static constexpr uint32_t kFastForMs = 60000;
  static constexpr uint32_t kSlowEveryMs = 30000;
  static constexpr uint32_t kResetLowMs = 20;

  enum class Event : uint8_t {
    None,
    Slower,  // the first minute is over without the chip: from now on every kSlowEveryMs
    Found,   // a later try found it; the touch works from this pass on
  };

  TouchRecovery(Cst66xxTouch& touch, Xl9555& expander, Delay& delay)
      : touch_(touch), expander_(expander), delay_(delay) {}

  // The try at start. True when the chip was found; false starts the retries.
  bool start(uint32_t nowMs);
  // One call per pass of the loop; tries only when a try is due and never once the chip is ready. Each event
  // is returned once, so the caller writes one line for it.
  Event service(uint32_t nowMs);

  bool retrying() const { return retrying_; }
  // The tries so far, the one at start included.
  uint32_t tries() const { return tries_; }
  // Milliseconds from the try at start to the one that found the chip; 0 until then.
  uint32_t foundAfterMs() const { return foundAfterMs_; }

private:
  void pulseReset();

  Cst66xxTouch& touch_;
  Xl9555& expander_;
  Delay& delay_;
  bool retrying_ = false;
  bool slower_ = false;
  uint32_t tries_ = 0;
  uint32_t startMs_ = 0;
  uint32_t lastTryMs_ = 0;
  uint32_t foundAfterMs_ = 0;
};

// Turns reports into what the interface understands: one touch per contact, at the moment the finger
// lands, and one hardware key per press.
//
// A key is reported only with a correct checksum and only on the way down. An invented key press jumps
// to another screen, a swallowed one costs a second press, so keys are strict; the finger is not (a
// finger report is used as the device has proven it works, without a checksum).
class TouchDecoder {
public:
  bool decode(const cst66xx::Report& report, ui::Input& out);
  void reset();

private:
  bool fingerDown_ = false;
  bool keyDown_[cst66xx::kKeyCount] = {};
};

}  // namespace board
