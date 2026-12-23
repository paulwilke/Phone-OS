#pragma once

// An in-memory file store that keeps the promises of the contract, including the hard
// one: a write that fails leaves the old content intact.
//
// Writes go through a scratch file (SafePath's kTempSuffix) like the real ones, so a
// failure can leave a half-written scratch file behind; it is invisible to the
// interface, as the contract says. Names are compared without regard to case (FAT).
//
// Scripting:
//   failNextWrite()      the next write fails halfway: half of the data reaches the
//                        scratch file, the old file stays
//   failAllWrites(bool)  every write fails before it starts (a full or missing card)
//   failRemoves(bool)    every remove fails and the file stays (a card that briefly does not answer)
//   failRenames(bool)    every rename fails and both names stay as they are
//   failNextReads(n)     the next n readAt() calls fail (a card that refuses a read now and then)
//   refuseNextSizes(n)   the next n fileSize() calls answer "no such file" (the card's refused open)
//   failLists(bool)      every list fails (a card that does not answer)
//   shortNextLists(n)    the next n lists succeed with nothing in them (a refused directory read)
//   hideFromNextList(name)  the next list that has `name` leaves it out
//   reverseLists(bool)   lists come in reverse order (a card lists in the order of its directory slots, not by name)
//   refuseReads(path)    every read of that file fails (a bad block); "" ends it
//   put(path, data)      sets a file without any checks, for the start of a test
// Reading back: scratchFileCount() (hidden scratch files in the store), bytesRead() (all bytes read and readAt()
// gave).

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <app/SafePath.h>
#include <hal/ConfigStore.h>

class FakeConfigStore : public ConfigStore {
public:
  bool read(const std::string& path, std::string& out, size_t maxBytes) override {
    out.clear();
    if (!refused_.empty() && key(path) == key(refused_)) return false;
    const File* f = file(path);
    if (!f) return false;
    out = f->data.substr(0, maxBytes);
    bytesRead_ += out.size();
    return true;
  }
  bool readTail(const std::string& path, std::string& out, size_t maxBytes) override {
    out.clear();
    const File* f = file(path);
    if (!f) return false;
    out = f->data.size() > maxBytes ? f->data.substr(f->data.size() - maxBytes) : f->data;
    return true;
  }
  bool readAt(const std::string& path, uint64_t offset, std::string& out, size_t maxBytes) override {
    out.clear();
    if (!refused_.empty() && key(path) == key(refused_)) return false;
    if (failReads_ > 0) {
      --failReads_;
      return false;
    }
    const File* f = file(path);
    if (!f) return false;
    if (offset < f->data.size()) out = f->data.substr((size_t)offset, maxBytes);
    bytesRead_ += out.size();
    return true;
  }
  int64_t fileSize(const std::string& path) override {
    if (refusedSizes_ > 0) {
      --refusedSizes_;
      return -1;
    }
    const File* f = file(path);
    return f ? (int64_t)f->data.size() : -1;
  }

  bool write(const std::string& path, std::string_view data) override {
    if (!safepath::valid(path.c_str()) || path.back() == '/') return false;
    if (failAll_) return false;
    if (!makeParent(path)) return false;
    const std::string scratch = key(path + safepath::kTempSuffix);
    if (failNext_) {
      failNext_ = false;
      files_[scratch] = {path + safepath::kTempSuffix, std::string(data.substr(0, data.size() / 2))};
      return false;
    }
    // The scratch file is complete, then it replaces the old file in one step.
    files_.erase(scratch);
    files_[key(path)] = {path, std::string(data)};
    return true;
  }
  bool append(const std::string& path, std::string_view data) override {
    if (!safepath::valid(path.c_str()) || path.back() == '/' || failAll_ || !makeParent(path)) return false;
    if (free_ >= 0 && (int64_t)data.size() > free_) return false;
    File& f = files_[key(path)];
    f.path = path;
    if (failNext_) {
      failNext_ = false;
      f.data.append(data.substr(0, data.size() / 2));
      return false;
    }
    f.data.append(data);
    if (free_ >= 0) free_ -= (int64_t)data.size();
    ++appends_;
    return true;
  }
  bool writeAt(const std::string& path, uint64_t offset, std::string_view data) override {
    if (!safepath::valid(path.c_str()) || failAll_) return false;
    const auto it = files_.find(key(path));
    if (it == files_.end() || offset + data.size() > it->second.data.size()) return false;
    it->second.data.replace((size_t)offset, data.size(), data);
    return true;
  }
  bool rename(const std::string& from, const std::string& to) override {
    if (!safepath::valid(from.c_str()) || !safepath::valid(to.c_str()) || failRenames_) return false;
    const auto it = files_.find(key(from));
    if (it == files_.end()) return false;
    File moved{to, it->second.data};
    files_.erase(it);
    files_[key(to)] = moved;
    return true;
  }
  int64_t freeBytes() override { return free_; }
  // The free space append() counts down from; -1 (the default) for "not known", which never runs out.
  void setFreeBytes(int64_t bytes) { free_ = bytes; }
  // How many append() calls succeeded.
  int appends() const { return appends_; }
  bool remove(const std::string& path) override {
    if (!safepath::valid(path.c_str()) || failRemoves_) return false;
    return files_.erase(key(path)) > 0;
  }
  bool list(const std::string& dir, std::vector<FileEntry>& out) override {
    out.clear();
    if (failLists_ || !safepath::valid(dir.c_str())) return false;
    if (shortLists_ > 0) {
      --shortLists_;
      return true;
    }
    std::string base = dir;
    if (base.back() != '/') base += '/';
    if (base != "/" && !dirs_.count(key(base.substr(0, base.size() - 1)))) return false;
    const std::string lowerBase = key(base);
    std::set<std::string> subdirs;
    for (const auto& [k, f] : files_) {
      if (isScratch(f.path) || k.compare(0, base.size(), lowerBase) != 0) continue;
      const std::string rest = f.path.substr(base.size());
      const size_t slash = rest.find('/');
      if (slash == std::string::npos) out.push_back({rest, f.data.size(), false});
      else subdirs.insert(rest.substr(0, slash));
    }
    for (const std::string& d : subdirs) out.push_back({d, 0, true});
    for (const auto& [lowerDir, original] : dirs_) {  // directories without files
      if (lowerDir.size() > base.size() && lowerDir.compare(0, base.size(), lowerBase) == 0 &&
          lowerDir.find('/', base.size()) == std::string::npos && !subdirs.count(original.substr(base.size()))) {
        out.push_back({original.substr(base.size()), 0, true});
      }
    }
    for (size_t i = 0; i < out.size() && !hidden_.empty(); ++i) {
      if (key(out[i].name) == key(hidden_)) {
        out.erase(out.begin() + (long)i);
        hidden_.clear();
      }
    }
    if (reverseLists_) std::reverse(out.begin(), out.end());
    return true;
  }

  // Scripting.
  void failNextWrite() { failNext_ = true; }
  void failAllWrites(bool fail) { failAll_ = fail; }
  void failRenames(bool fail) { failRenames_ = fail; }
  void failRemoves(bool fail) { failRemoves_ = fail; }
  void failNextReads(int count) { failReads_ = count; }
  void refuseNextSizes(int count) { refusedSizes_ = count; }
  void failLists(bool fail) { failLists_ = fail; }
  void shortNextLists(int count) { shortLists_ = count; }
  void reverseLists(bool reverse) { reverseLists_ = reverse; }
  void hideFromNextList(const std::string& name) { hidden_ = name; }
  uint64_t bytesRead() const { return bytesRead_; }
  void refuseReads(const std::string& path) { refused_ = path; }
  void put(const std::string& path, const std::string& data) {
    makeParent(path);
    files_[key(path)] = {path, data};
  }
  size_t scratchFileCount() const {
    size_t n = 0;
    for (const auto& kv : files_) n += isScratch(kv.second.path);
    return n;
  }

private:
  struct File {
    std::string path;  // as it was written, for listing
    std::string data;
  };

  static std::string key(std::string s) {
    for (char& c : s) {
      if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    }
    return s;
  }
  static bool isScratch(const std::string& path) { return safepath::endsWith(path.c_str(), safepath::kTempSuffix); }

  const File* file(const std::string& path) const {
    if (!safepath::valid(path.c_str())) return nullptr;
    const auto it = files_.find(key(path));
    return it == files_.end() ? nullptr : &it->second;
  }
  // Creates the directory a file lives in when its own parent exists: one level.
  bool makeParent(const std::string& path) {
    const size_t slash = path.rfind('/');
    if (slash == 0) return true;
    const std::string parent = path.substr(0, slash);
    if (dirs_.count(key(parent))) return true;
    const size_t up = parent.rfind('/');
    if (up != 0 && !dirs_.count(key(parent.substr(0, up)))) return false;
    dirs_[key(parent)] = parent;
    return true;
  }

  std::map<std::string, File> files_;
  std::map<std::string, std::string> dirs_;  // lower case -> as written
  bool failNext_ = false;
  bool failAll_ = false;
  bool failRemoves_ = false;
  bool failRenames_ = false;
  int failReads_ = 0;
  int refusedSizes_ = 0;
  bool failLists_ = false;
  int shortLists_ = 0;
  bool reverseLists_ = false;
  uint64_t bytesRead_ = 0;
  std::string hidden_;
  std::string refused_;
  int64_t free_ = -1;
  int appends_ = 0;
};
