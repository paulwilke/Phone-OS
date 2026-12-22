#include "apps/reader/Zip.h"

#include "apps/reader/Inflate.h"

#include <algorithm>

namespace apps {
namespace reader {

namespace {

constexpr uint32_t kEndSignature = 0x06054b50;
constexpr uint32_t kEntrySignature = 0x02014b50;
constexpr uint32_t kLocalSignature = 0x04034b50;
constexpr size_t kEndSize = 22;
constexpr size_t kMaxComment = 0xFFFF;

uint16_t u16(const std::string& s, size_t at) { return (uint16_t)((uint8_t)s[at] | (uint8_t)s[at + 1] << 8); }
uint32_t u32(const std::string& s, size_t at) { return (uint32_t)u16(s, at) | (uint32_t)u16(s, at + 2) << 16; }

}  // namespace

Zip::Error Zip::open(ByteSource& source) {
  source_ = &source;
  entries_.clear();
  byName_.clear();
  const int64_t size = source.size();
  if (size < 0) return Error::Unreadable;
  if ((uint64_t)size < kEndSize) return Error::NotZip;
  // The end record is the last thing in the file, followed only by a comment of at most 64 KB.
  const uint64_t tailSize = (uint64_t)size < kEndSize + kMaxComment ? (uint64_t)size : kEndSize + kMaxComment;
  std::string tail;
  if (!source.read((uint64_t)size - tailSize, (size_t)tailSize, tail)) return Error::Unreadable;
  size_t end = std::string::npos;
  for (size_t i = tail.size() - kEndSize + 1; i-- > 0;) {
    if (u32(tail, i) == kEndSignature) {
      end = i;
      break;
    }
  }
  if (end == std::string::npos) return Error::NotZip;
  const uint16_t count = u16(tail, end + 10);
  const uint32_t dirSize = u32(tail, end + 12);
  const uint32_t dirOffset = u32(tail, end + 16);
  if (count == 0xFFFF || dirSize == 0xFFFFFFFF || dirOffset == 0xFFFFFFFF) return Error::Unsupported;   // ZIP64
  if ((uint64_t)dirOffset + dirSize > (uint64_t)size || dirSize > kMaxDirectory) return Error::NotZip;
  std::string dir;
  if (!source.read(dirOffset, dirSize, dir)) return Error::Unreadable;
  size_t at = 0;
  for (uint16_t i = 0; i < count; ++i) {
    if (dir.size() - at < 46 || u32(dir, at) != kEntrySignature) return Error::NotZip;
    Entry e;
    e.encrypted = (u16(dir, at + 8) & 1) != 0;
    e.method = u16(dir, at + 10);
    e.packed = u32(dir, at + 20);
    e.size = u32(dir, at + 24);
    const size_t nameLen = u16(dir, at + 28), extraLen = u16(dir, at + 30), commentLen = u16(dir, at + 32);
    e.local = u32(dir, at + 42);
    if (dir.size() - at - 46 < nameLen + extraLen + commentLen) return Error::NotZip;
    e.name = dir.substr(at + 46, nameLen);
    at += 46 + nameLen + extraLen + commentLen;
    entries_.push_back(std::move(e));
  }
  byName_.resize(entries_.size());
  for (uint32_t i = 0; i < byName_.size(); ++i) byName_[i] = i;
  std::stable_sort(byName_.begin(), byName_.end(), [&](uint32_t a, uint32_t b) { return entries_[a].name < entries_[b].name; });
  return Error::None;
}

const Zip::Entry* Zip::find(std::string_view name) const {
  const auto at = std::lower_bound(byName_.begin(), byName_.end(), name,
                                   [&](uint32_t i, std::string_view n) { return std::string_view(entries_[i].name) < n; });
  return at != byName_.end() && entries_[*at].name == name ? &entries_[*at] : nullptr;
}

bool Zip::plausible(const Entry& entry) {
  if (entry.method == 0) return entry.packed == entry.size;
  if (entry.method != 8) return true;   // refused by stream() for its method
  return entry.packed <= (uint64_t)entry.size + entry.size / 8 + 1024 && entry.size <= (uint64_t)entry.packed * 1032;
}

Zip::Error Zip::stream(const Entry& entry, InflateStream& stream, uint64_t limit) {
  if (!source_) return Error::Unreadable;
  if (entry.encrypted || (entry.method != 0 && entry.method != 8)) return Error::Unsupported;
  if (entry.size > limit) return Error::TooLarge;
  // Stored bytes are the entry itself; deflate makes data at most a little larger, even data that does not
  // compress (an encoder stores such blocks with five bytes of header each), and at most 1032 times smaller.
  if (!plausible(entry)) return Error::Broken;
  const int64_t fileSize = source_->size();
  if (fileSize < 0) return Error::Unreadable;
  std::string head;
  if (!source_->read(entry.local, 30, head)) return Error::Unreadable;
  if (u32(head, 0) != kLocalSignature) return Error::NotZip;
  // The local header has its own name and extra lengths, which may differ from the directory's.
  const uint64_t data = (uint64_t)entry.local + 30 + u16(head, 26) + u16(head, 28);
  if (data + entry.packed > (uint64_t)fileSize) return Error::Broken;
  // Unpacked to the size the directory gives, which is within `limit`: data that goes on beyond it is damaged.
  stream.begin(*source_, data, entry.packed, entry.size, entry.method == 0);
  return Error::None;
}

Zip::Error Zip::read(const Entry& entry, std::string& out, size_t limit) {
  out.clear();
  InflateStream s;
  const Error e = stream(entry, s, limit);
  if (e != Error::None) return e;
  out.reserve(entry.size);
  InflateResult r = InflateResult::Ok;
  while (r == InflateResult::Ok && !s.finished() && out.size() <= entry.size)
    r = s.more(out, entry.size - out.size() + 1);
  if (r == InflateResult::Ok && s.finished() && out.size() == entry.size) return Error::None;
  out.clear();
  out.shrink_to_fit();
  return s.unreadable() ? Error::Unreadable : Error::Broken;
}

}  // namespace reader
}  // namespace apps
