#pragma once

// Switches the device off before the cell is damaged (decision D-5), and early enough in standby that it can be
// switched on once more (decision D-71). Two lines:
//
//   empty    kLowVoltageMv (3300 mV): always. The cell is a 3.7 V lithium-polymer cell and nothing in the repository
//            shows a protection circuit, so the firmware protects it.
//   reserve  kReserveMv (3450 mV): only while nobody uses the device (PowerDecision::standby). On 2026-12-17 a device
//            that the empty line had switched off was switched on for one SMS; the start sagged the voltage under the
//            empty line and the guard switched it off again a minute later, one second after the SMS left. Switched
//            off at the reserve line in standby, the cell keeps about 100 mAh for that start, and the start may use
//            them down to the empty line because a person uses the device then.
//
// Each line needs kLowVoltageHoldMs below it without a break, because the voltage dips while the modem sends and a
// dip must not switch the device off; a reading at or above the line, a cable, a reading that is not known, and
// for the reserve line any use of the device, start the count of that line again.
//
// Pure logic: the caller samples (every few seconds) and carries out the switch-off.

#include <cstdint>

#include "../hal/Power.h"

namespace board {

constexpr int kLowVoltageMv = kBatteryEmptyMv;
constexpr int kReserveMv = kBatteryReserveMv;
constexpr uint32_t kLowVoltageHoldMs = 60000;

enum class SwitchOff : uint8_t {
  None,     // nothing to do, or a person asked for it (the menu)
  Reserve,  // a minute in standby below the reserve line
  Empty,    // a minute below the empty line
};

// The word under the picture when the device switches off.
inline const char* switchOffWordKey(SwitchOff why) {
  switch (why) {
    case SwitchOff::Reserve: return "power.battery-reserve";
    case SwitchOff::Empty: return "power.battery-empty";
    case SwitchOff::None: break;
  }
  return "power.switched-off";
}

class LowVoltageGuard {
public:
  // `millivolts` 0 means unknown; `standby` is PowerDecision::standby. Says whether to switch off now, and why.
  SwitchOff update(uint32_t nowMs, int millivolts, bool onBattery, bool standby) {
    const bool known = onBattery && millivolts > 0;
    const bool empty = held(empty_, nowMs, known && millivolts < kLowVoltageMv);
    const bool reserve = held(reserve_, nowMs, known && standby && millivolts < kReserveMv);
    if (empty) return SwitchOff::Empty;
    if (reserve) return SwitchOff::Reserve;
    return SwitchOff::None;
  }

private:
  struct Count {
    bool below = false;
    uint32_t since = 0;
  };

  static bool held(Count& c, uint32_t nowMs, bool below) {
    if (!below) {
      c.below = false;
      return false;
    }
    if (!c.below) {
      c.below = true;
      c.since = nowMs;
    }
    return (uint32_t)(nowMs - c.since) >= kLowVoltageHoldMs;
  }

  Count empty_;
  Count reserve_;
};

}  // namespace board
