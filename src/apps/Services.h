#pragma once

// What the core gives an app built into the firmware (D-77), and nothing else.
//
// An app never sees `AppCore`: it cannot dial, send a text, start an SOS, read a contact or a position.
// scripts/check_layers.py holds src/apps/ to that: it may include src/apps/, src/hal/, src/i18n/ and the parts
// of src/ui/ that draw (a list, the soft keys, text), and nothing that reaches the core, not even through
// another header. That prevents a slip, not an intent; the apps are code of the project, reviewed and tested
// like the core. src/boot/ fills these in from the core.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "hal/ConfigStore.h"

namespace apps {

// The state of the phone as far as an app may know it. Read only; no numbers, no names.
struct Conditions {
  bool callActive = false;    // a call rings, is dialled or runs: the app gives way
  bool schoolTime = false;    // the parents' school time is running
  bool externalPower = false; // a cable is in
  int batteryMillivolts = -1; // -1: not known
};

// The wall clock in the device's zone; `known` is false before the network or the parents' page set it.
struct LocalTime {
  bool known = false;
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
};

class Services {
public:
  virtual ~Services() = default;
  virtual Conditions conditions() = 0;
  virtual LocalTime now() = 0;
  // A line for system.log; the app's name comes first by convention ("Recorder: ...").
  virtual void log(const std::string& line) = 0;
};

// The app's own folder on the card. Names are plain file names (letters, digits, . _ -), never paths: the app
// cannot reach another folder through it.
class Folder {
public:
  struct Entry {
    std::string name;
    int64_t size = 0;
  };

  Folder(ConfigStore& store, std::string dir) : store_(store), dir_(std::move(dir)) {}

  static bool validName(std::string_view name) {
    if (name.empty() || name.size() > 40 || name[0] == '.') return false;
    for (char c : name) {
      const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
      if (!ok) return false;
    }
    return true;
  }

  // The files of the folder (no directories); empty when the folder does not exist yet.
  std::vector<Entry> list() {
    std::vector<FileEntry> all;
    std::vector<Entry> out;
    if (!store_.list(dir_, all)) return out;
    for (const FileEntry& e : all)
      if (!e.isDir && validName(e.name)) out.push_back({e.name, (int64_t)e.size});
    return out;
  }
  int64_t size(const std::string& name) { return validName(name) ? store_.fileSize(path(name)) : -1; }
  bool read(const std::string& name, uint64_t offset, std::string& out, size_t max) {
    out.clear();
    return validName(name) && store_.readAt(path(name), offset, out, max);
  }
  bool append(const std::string& name, std::string_view data) { return validName(name) && store_.append(path(name), data); }
  bool writeAt(const std::string& name, uint64_t offset, std::string_view data) {
    return validName(name) && store_.writeAt(path(name), offset, data);
  }
  bool remove(const std::string& name) { return validName(name) && store_.remove(path(name)); }
  int64_t freeBytes() { return store_.freeBytes(); }
  const std::string& dir() const { return dir_; }

private:
  std::string path(const std::string& name) const { return dir_ + "/" + name; }

  ConfigStore& store_;
  std::string dir_;
};

}  // namespace apps
