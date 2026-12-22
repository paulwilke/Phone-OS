#pragma once

// The crash lock of an app (D-77): when the device started again after a crash or the watchdog while an app's page
// was open, the app is switched off in settings.toml, where the parents switched it on. They see it off on their
// page and switch it on again when they want; until then the phone runs without it. The rest of the file stays
// as it is, comments included: only the one line changes.

#include <string>

#include "hal/ConfigStore.h"

namespace config {

// Sets `enabled = false` in `[section]` of the text of settings.toml. True when the text changed: false when the
// section or the key is not there (the app is off by default) or already false.
inline bool switchOffApp(std::string& text, const std::string& section) {
  const auto trim = [](const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r");
    const size_t b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
  };
  bool inside = false;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    const std::string line = trim(text.substr(start, end - start));
    if (!line.empty() && line[0] == '[') {
      inside = line == "[" + section + "]";
    } else if (inside && line.compare(0, 7, "enabled") == 0) {
      const size_t eq = line.find('=');
      if (eq != std::string::npos && trim(line.substr(7, eq - 7)).empty()) {
        std::string value = trim(line.substr(eq + 1));
        const size_t hash = value.find('#');
        if (hash != std::string::npos) value = trim(value.substr(0, hash));
        if (value == "false") return false;
        text.replace(start, end - start, "enabled = false");
        return true;
      }
    }
    if (end == text.size()) break;
    start = end + 1;
  }
  return false;
}

// The crash lock at a start: `section` switched off in /config/settings.toml. False when the card could not be
// read or written now (after a crash it may not answer at the first start): the host keeps the mark and tries
// again at the next start, so that a lock is never lost. True when it was written, or the app is off already.
inline bool applyCrashLock(ConfigStore& store, const std::string& section) {
  std::string settings;
  if (!store.read("/config/settings.toml", settings, 32768)) return false;
  if (!switchOffApp(settings, section)) return true;   // off already, or not in the file: off by default
  return store.write("/config/settings.toml", settings);
}

}  // namespace config
