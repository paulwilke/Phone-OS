#pragma once

// The emergency mode on the card (D-96): one line of words (EmergencyMode::encode) in /emergency-mode.txt, so that the
// mode lasts over a restart and an empty battery until somebody ends it. The file is written when something changes
// in the mode and never otherwise; a device on which the mode was never used has none.
//
// The card refuses a read or a write now and then (issue 113). Neither may lose the mode, so both are tried again
// every kRetryMs: a read until the card gives the file or its listing has shown kMissingTimes that there is none (a
// listing can leave a file out, or be empty), a write until the card has taken it. What somebody does at the device in the meantime counts more than a file not read yet.

#include <cstdint>
#include <string>

#include "../app/AppCore.h"
#include "../hal/ConfigStore.h"

namespace boot {

class EmergencyModeFile {
public:
  static constexpr const char* kPath = "/emergency-mode.txt";
  static constexpr uint32_t kRetryMs = 10000;
  // A card that never answers is not asked for ever; the settings are not there then either.
  static constexpr int kReadTries = 60;
  static constexpr int kMissingTimes = 3;

  EmergencyModeFile(ConfigStore& store, AppCore& core) : store_(store), core_(core) {}

  // Every pass of the main loop.
  void poll(uint32_t nowMs);

private:
  enum class Read { Done, Missing, Refused };
  Read read();

  ConfigStore& store_;
  AppCore& core_;
  bool reading_ = true;
  int tries_ = 0;
  int missing_ = 0;
  bool refusalLogged_ = false;
  uint32_t lastReadMs_ = 0;
  bool writeFailed_ = false;
  uint32_t lastWriteMs_ = 0;
};

}  // namespace boot
