#include "EmergencyModeFile.h"

#include <vector>

namespace boot {

EmergencyModeFile::Read EmergencyModeFile::read() {
  constexpr size_t kMaxBytes = 128;   // five short words
  std::string words;
  if (store_.read(kPath, words, kMaxBytes)) {
    core_.restoreEmergencyMode(words);
    return Read::Done;
  }
  std::vector<FileEntry> entries;
  // The card holds the settings at least: an empty listing is one the card did not give.
  if (!store_.list("/", entries) || entries.empty()) return Read::Refused;
  for (const FileEntry& entry : entries)
    if (!entry.isDir && entry.name == kPath + 1) return Read::Refused;   // it is there
  return Read::Missing;
}

void EmergencyModeFile::poll(uint32_t nowMs) {
  const bool changed = core_.takeUnsavedEmergencyMode();
  if (changed) reading_ = false;
  if (reading_ && (tries_ == 0 || nowMs - lastReadMs_ >= kRetryMs)) {
    lastReadMs_ = nowMs;
    ++tries_;
    const Read result = read();
    if (result == Read::Missing) ++missing_;
    if (result == Read::Done || missing_ >= kMissingTimes) {
      reading_ = false;
    } else if (result == Read::Refused && !refusalLogged_) {
      refusalLogged_ = true;
      core_.log("Emergency mode: its file cannot be read, trying again");
    } else if (tries_ >= kReadTries) {
      reading_ = false;
      core_.log("Emergency mode: its file cannot be read, given up");
    }
  }
  if (!changed) return;
  if (writeFailed_ && nowMs - lastWriteMs_ < kRetryMs) {
    core_.noteEmergencyModeNotSaved();
    return;
  }
  lastWriteMs_ = nowMs;
  if (store_.write(kPath, core_.emergencyModeWords())) {
    writeFailed_ = false;
    return;
  }
  if (!writeFailed_) core_.log("Emergency mode: the card did not take it, trying again");
  writeFailed_ = true;
  core_.noteEmergencyModeNotSaved();
}

}  // namespace boot
