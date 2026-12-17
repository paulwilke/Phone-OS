#pragma once

// Why the processor started, and the watchdog of the loop (decision D-76).
//
// Before D-76 the firmware neither watched its loop nor said why it had started: a loop that hung left the phone
// silent until someone pressed the reset, and after a restart the logs could not tell a crash from a flat battery
// or a flash. The device maps the chip's reset reason onto this list (device/main.cpp) and writes the line below
// as the first line of a start, so system.log on the card says it too.

#include <cstdint>
#include <string>

namespace board {

// The longest a loop pass may take before the watchdog restarts the device. The longest passes known are the
// start of the motion page (about 11 s) and the wait of the switch-off (up to 10 s); the SDK's 5 s would end both.
// A pass in daily use takes at most 1.6 s (energy.log, 2026-12).
constexpr uint32_t kLoopWatchdogSeconds = 30;

enum class ResetCause : uint8_t {
  PowerOn,    // the supply came (the power key after a switch-off, or a battery put in)
  Software,   // the firmware restarted itself: the console's restart, a new configuration, a flash
  Crash,      // a fault in the firmware (an exception, a failed assertion)
  Watchdog,   // the loop or an interrupt hung
  Brownout,   // the supply sagged below what the chip runs on
  Sleep,      // woken from deep sleep
  External,   // the reset line
  Unknown,
};

// A start after the firmware failed, as opposed to one that someone or something wanted.
constexpr bool startedAfterFailure(ResetCause cause) { return cause == ResetCause::Crash || cause == ResetCause::Watchdog; }

inline std::string resetCauseLine(ResetCause cause) {
  switch (cause) {
    case ResetCause::PowerOn: return "Boot: started after the supply came on";
    case ResetCause::Software: return "Boot: started after a restart by the firmware";
    case ResetCause::Crash: return "Boot: started after a crash of the firmware";
    case ResetCause::Watchdog:
      return "Boot: started after the watchdog: the loop hung for " + std::to_string(kLoopWatchdogSeconds) + " s or an interrupt hung";
    case ResetCause::Brownout: return "Boot: started after the supply sagged too low (brownout)";
    case ResetCause::Sleep: return "Boot: started after deep sleep";
    case ResetCause::External: return "Boot: started after the reset line";
    case ResetCause::Unknown: break;
  }
  return "Boot: started for a reason the chip does not name";
}

}  // namespace board
