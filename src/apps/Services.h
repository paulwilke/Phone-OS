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
  // Milliseconds since the start, to say in the log how long a piece of work took; 0 where nothing counts them.
  virtual uint32_t uptimeMs() { return 0; }
  // The bytes of the loop's stack that were never used so far (its high-water mark), to say in the log how much
  // room is left; -1 where nothing measures it.
  virtual int32_t stackLeft() { return -1; }
  // The app (its section in settings.toml) runs, from the start of its page to its end, its work on the card
  // included: a crash or a hang meanwhile switches it off at the next start (the crash lock, D-77, D-83).
  virtual void running(const char* app, bool on) {
    (void)app;
    (void)on;
  }
};

// The app's own folder on the card. Names are plain file names (letters, digits, . _ -), never paths: the app
// cannot reach another folder through it.
//
// The book reader's folder also takes the names a computer gives a copied book (D-83): any UTF-8 name with
// spaces and letters such as umlauts, still never a path: no slash or backslash, no control character, nothing
// that starts with a dot (so neither "." nor ".."), at most 255 bytes.
class Folder {
public:
  struct Entry {
    std::string name;
    int64_t size = 0;
  };
  enum class Names : uint8_t { Plain, Unicode };

  Folder(ConfigStore& store, std::string dir, Names names = Names::Plain)
      : store_(store), dir_(std::move(dir)), names_(names) {}

  static bool validName(std::string_view name) {
    if (name.empty() || name.size() > 40 || name[0] == '.') return false;
    for (char c : name) {
      const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
      if (!ok) return false;
    }
    return true;
  }

  // The rule of the books folder (D-83), the same as the card's own for files in /books/ (safepath::validBookName):
  // UTF-8, at most 120 bytes, never a path, nothing FAT refuses or changes.
  static bool validUnicodeName(std::string_view name) {
    if (name.empty() || name.size() > 120 || name[0] == '.') return false;
    for (size_t i = 0; i < name.size();) {
      const uint8_t c = (uint8_t)name[i];
      if (c < 0x20 || c == 0x7F || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
          c == '>' || c == '|')
        return false;
      const size_t len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
      if (len == 0 || i + len > name.size()) return false;
      for (size_t k = 1; k < len; ++k)
        if (((uint8_t)name[i + k] & 0xC0) != 0x80) return false;
      const uint8_t second = len > 1 ? (uint8_t)name[i + 1] : 0;
      if ((c == 0xE0 && second < 0xA0) || (c == 0xED && second >= 0xA0) || (c == 0xF0 && second < 0x90) ||
          (c == 0xF4 && second >= 0x90))
        return false;
      i += len;
    }
    return name.back() != ' ' && name.back() != '.';
  }

  bool valid(std::string_view name) const { return names_ == Names::Unicode ? validUnicodeName(name) : validName(name); }

  // The files of the folder (no directories); empty when the folder does not exist yet.
  std::vector<Entry> list() {
    std::vector<Entry> out;
    list(out);
    return out;
  }
  // The same, false when the card gave no listing (a missing folder or a card that did not answer): `out` is
  // empty then, which a caller must not take for a folder without files.
  bool list(std::vector<Entry>& out) {
    out.clear();
    std::vector<FileEntry> all;
    if (!store_.list(dir_, all)) return false;
    for (const FileEntry& e : all)
      if (!e.isDir && valid(e.name)) out.push_back({e.name, (int64_t)e.size});
    return true;
  }
  int64_t size(const std::string& name) { return valid(name) ? store_.fileSize(path(name)) : -1; }
  bool read(const std::string& name, uint64_t offset, std::string& out, size_t max) {
    out.clear();
    return valid(name) && store_.readAt(path(name), offset, out, max);
  }
  // The whole file, replaced through the card's safe write.
  bool write(const std::string& name, std::string_view data) { return valid(name) && store_.write(path(name), data); }
  bool append(const std::string& name, std::string_view data) { return valid(name) && store_.append(path(name), data); }
  bool writeAt(const std::string& name, uint64_t offset, std::string_view data) {
    return valid(name) && store_.writeAt(path(name), offset, data);
  }
  bool remove(const std::string& name) { return valid(name) && store_.remove(path(name)); }
  int64_t freeBytes() { return store_.freeBytes(); }
  const std::string& dir() const { return dir_; }

private:
  std::string path(const std::string& name) const { return dir_ + "/" + name; }

  ConfigStore& store_;
  std::string dir_;
  Names names_;
};

}  // namespace apps
