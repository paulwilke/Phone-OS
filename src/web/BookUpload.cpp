#include "BookUpload.h"

#include <algorithm>

#include "../app/Crc32.h"
#include "../app/SafePath.h"

namespace web {

namespace {

bool endsWithNoCase(std::string_view s, std::string_view suffix) {
  if (s.size() < suffix.size()) return false;
  for (size_t i = 0; i < suffix.size(); ++i) {
    char c = s[s.size() - suffix.size() + i];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c != suffix[i]) return false;
  }
  return true;
}

}  // namespace

bool BookUpload::bookName(std::string_view name) {
  if (!safepath::validBookName(name.data(), name.size())) return false;
  if (!endsWithNoCase(name, ".txt") && !endsWithNoCase(name, ".epub")) return false;
  return true;  // ".txt" alone is no name: validBookName refuses a leading dot
}

void BookUpload::abort() {
  if (store_.fileSize(kScratch) >= 0) store_.remove(kScratch);
  active_ = false;
}

BookUpload::Result BookUpload::start(std::string_view name, uint64_t size, uint32_t& id) {
  if (!bookName(name)) return Result::BadName;
  if (size == 0 || size > kMaxBook) return Result::BadSize;
  abort();  // an earlier upload that did not finish
  doneId_ = 0;
  const int64_t free = store_.freeBytes();
  if (free >= 0 && (uint64_t)free < size + (uint64_t)kReserve) return Result::NoRoom;
  active_ = true;
  id_ = id = nextId_++;
  path_ = std::string(kDir) + std::string(name);
  size_ = size;
  received_ = 0;
  crc_ = 0;
  return Result::Ok;
}

BookUpload::Result BookUpload::part(uint32_t id, uint64_t at, std::string_view data, bool hasCrc, uint32_t crc) {
  if (!active_ && doneId_ != 0 && id == doneId_) {
    // the answer to the last piece got lost: the same piece again is answered as before
    if (at == doneAt_ && at + data.size() == size_ && hasCrc && crc == doneCrc_) return Result::DoneBefore;
    return Result::UnknownId;
  }
  if (!active_ || id != id_) return Result::UnknownId;
  if (at != received_) return Result::WrongOffset;
  if (data.empty() || at + data.size() > size_) return Result::BadSize;
  const bool last = at + data.size() == size_;
  if (last && !hasCrc) return Result::NoChecksum;  // nothing appended: the page can send the piece again
  if (!store_.append(kScratch, data)) {
    abort();
    return Result::WriteFailed;
  }
  crc_ = checksum::crc32(reinterpret_cast<const uint8_t*>(data.data()), data.size(), crc_);
  received_ += data.size();
  if (!last) return Result::Ok;
  active_ = false;
  if (store_.fileSize(kScratch) != (int64_t)size_ || crc_ != crc) {
    abort();
    return Result::Damaged;
  }
  if (!store_.rename(kScratch, path_)) {
    abort();
    return Result::WriteFailed;
  }
  doneId_ = id_;
  doneAt_ = at;
  doneCrc_ = crc;
  return Result::Done;
}

BookUpload::Result BookUpload::remove(std::string_view name) {
  if (!bookName(name)) return Result::BadName;
  const std::string path = std::string(kDir) + std::string(name);
  if (store_.fileSize(path) < 0) return Result::NotFound;
  if (!store_.remove(path)) return Result::WriteFailed;
  removed_ = path;
  if (!active_ && path == path_) doneId_ = 0;   // the book of the last upload is gone: its last piece is not "done"
  return Result::Done;
}

int64_t BookUpload::freeBytes() {
  const int64_t free = store_.freeBytes();
  if (free < 0 || active_) return free;
  const int64_t stale = store_.fileSize(kScratch);
  return stale > 0 ? free + stale : free;
}

bool BookUpload::list(std::vector<FileEntry>& books) {
  books.clear();
  std::vector<FileEntry> entries;
  if (!store_.list("/books", entries)) return true;  // no folder yet (or no card): no books
  for (const FileEntry& e : entries)
    if (!e.isDir && bookName(e.name)) books.push_back(e);
  std::sort(books.begin(), books.end(), [](const FileEntry& a, const FileEntry& b) { return a.name < b.name; });
  return true;
}

}  // namespace web
