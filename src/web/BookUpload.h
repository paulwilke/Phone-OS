#pragma once

// Books for the reader over the parents' page (D-84), as they are: a .txt or .epub file goes to /books/ on the
// card byte for byte, the same file a computer would copy there.
//
// A request carries at most http::kMaxBody (8192) bytes, so a book comes in pieces:
//   start(name, size)          a new upload; an unfinished one before it is dropped
//   part(id, at, data, crc)    the bytes from `at` on; `at` must be what has arrived so far, so a page whose
//                              answer got lost asks again from there. The last piece carries the CRC-32 of
//                              the whole book.
// The pieces collect in one scratch file (kScratch), which the shelf does not show. Only when every byte has
// arrived and the size and the CRC-32 agree does the scratch file get the book's name, replacing a book of
// that name (ConfigStore::rename keeps a whole copy of the old book until the new one has its name). Anything
// that goes wrong on the way removes the scratch file and leaves the books as they were.
//
// The answer to the last piece may get lost after the book is in place; the page then sends that piece again,
// and it is answered DoneBefore, never "no such upload". A book deleted meanwhile, or a new upload, ends that.
//
// Every name is a file name directly in /books/ (safepath::validBookName: letters of any language and blanks,
// at most 120 bytes, never a "/" or a "..") that ends in .txt or .epub. Nothing outside /books/ is ever written
// or deleted here, and nothing in it but books.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../hal/ConfigStore.h"

namespace web {

class BookUpload {
public:
  static constexpr const char* kDir = "/books/";
  static constexpr const char* kScratch = "/books/upload.part";
  // The largest book: an EPUB with pictures is a few megabytes; a book of 32 MB is hours of sending.
  static constexpr uint64_t kMaxBook = 32ull * 1024 * 1024;
  // What stays free on the card beyond the book: the configuration, the log and the reader's place file.
  static constexpr int64_t kReserve = 256 * 1024;

  enum class Result {
    Ok,           // the piece arrived; more are to come
    Done,         // the book is in place
    DoneBefore,   // the last piece again, after Done: the book was already in place
    BadName,      // not a book name (see above)
    BadSize,      // 0 or more than kMaxBook, or a piece that goes past the size
    NoRoom,       // the card has not enough space
    UnknownId,    // no upload with this id (another one started, or the device restarted)
    WrongOffset,  // `at` is not what has arrived; received() says what has
    NoChecksum,   // the last piece came without the CRC-32
    Damaged,      // all bytes arrived, but the size or the CRC-32 does not agree
    WriteFailed,  // the card refused a write, a rename or a delete
    NotFound,     // no such book (delete)
  };

  explicit BookUpload(ConfigStore& store) : store_(store) {}

  // True for a file name a book may have: see above.
  static bool bookName(std::string_view name);

  Result start(std::string_view name, uint64_t size, uint32_t& id);
  // `crc` is used only on the last piece, where `hasCrc` must be true.
  Result part(uint32_t id, uint64_t at, std::string_view data, bool hasCrc, uint32_t crc);
  // Deletes a book; an upload that is going on is not touched (it may even be the same name, which it then
  // gets back when it is done).
  Result remove(std::string_view name);
  // The books on the card, sorted by name: the .txt and .epub files directly in /books/. A folder the card does
  // not have is an empty list.
  bool list(std::vector<FileEntry>& books);

  uint64_t received() const { return received_; }
  // The card's free space as an upload would have it: a scratch file left by an upload that did not finish (a
  // restart, a page that was closed) counts as free, because the next start() removes it.
  int64_t freeBytes();
  // The book's path once Done, for the log.
  const std::string& path() const { return path_; }
  // The path of the book remove() deleted, for the log.
  const std::string& removed() const { return removed_; }

private:
  void abort();

  ConfigStore& store_;
  bool active_ = false;
  uint32_t id_ = 0;
  uint32_t nextId_ = 1;
  std::string path_;
  uint64_t size_ = 0;
  uint64_t received_ = 0;
  uint32_t crc_ = 0;
  // The upload that was done last (doneId_ 0: none), so that its last piece can come again.
  uint32_t doneId_ = 0;
  uint64_t doneAt_ = 0;
  uint32_t doneCrc_ = 0;
  std::string removed_;
};

}  // namespace web
