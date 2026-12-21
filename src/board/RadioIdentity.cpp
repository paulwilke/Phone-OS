#include "RadioIdentity.h"

#include <cctype>
#include <cstring>
#include <vector>

namespace board {

namespace {

// Whether the root shows the identity file. A card that cannot list counts as showing it: a file wrongly taken
// for missing would be overwritten, one wrongly taken for there only costs a new key pair until the next start.
bool mayBeThere(ConfigStore& store) {
  std::vector<FileEntry> entries;
  if (!store.list("/", entries)) return true;
  const char* name = kRadioIdentityPath + 1;
  for (const FileEntry& e : entries) {
    if (e.isDir || e.name.size() != strlen(name)) continue;
    bool same = true;
    for (size_t i = 0; i < e.name.size() && same; ++i)
      same = tolower((unsigned char)e.name[i]) == tolower((unsigned char)name[i]);
    if (same) return true;
  }
  return false;
}

int nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

RadioIdentityFile readRadioIdentity(ConfigStore& store, size_t keyBytes) {
  RadioIdentityFile result;
  std::string text;
  bool read = false;
  for (int attempt = 0; attempt < kRadioIdentityReadTries && !read; ++attempt) {
    const int64_t size = store.fileSize(kRadioIdentityPath);
    if (size < 0) continue;
    if ((uint64_t)size > kRadioIdentityMaxFileBytes) {
      result.state = RadioIdentityFile::State::Damaged;
      return result;
    }
    read = store.read(kRadioIdentityPath, text, kRadioIdentityMaxFileBytes);
  }
  if (!read) {
    result.state = mayBeThere(store) ? RadioIdentityFile::State::Unreadable : RadioIdentityFile::State::Missing;
    return result;
  }
  if (!fromHex(text, result.bytes) || result.bytes.size() != keyBytes) {
    result.bytes.clear();
    result.state = RadioIdentityFile::State::Damaged;
    return result;
  }
  result.state = RadioIdentityFile::State::Read;
  return result;
}

bool storeNewRadioIdentity(ConfigStore& store, RadioIdentityFile::State found, const std::string& bytes) {
  if (bytes.empty()) return false;
  if (found != RadioIdentityFile::State::Missing && found != RadioIdentityFile::State::Damaged) return false;
  return store.write(kRadioIdentityPath, toHex(bytes) + "\n");
}

std::string toHex(const std::string& bytes) {
  static const char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (unsigned char c : bytes) {
    out += digits[c >> 4];
    out += digits[c & 15];
  }
  return out;
}

bool fromHex(const std::string& text, std::string& bytes) {
  bytes.clear();
  int high = -1;
  for (char c : text) {
    if (c == '\n' || c == '\r' || c == ' ') continue;
    const int value = nibble(c);
    if (value < 0) {
      bytes.clear();
      return false;
    }
    if (high < 0) {
      high = value;
    } else {
      bytes += static_cast<char>(high * 16 + value);
      high = -1;
    }
  }
  if (high >= 0) {
    bytes.clear();
    return false;
  }
  return true;
}

}  // namespace board
