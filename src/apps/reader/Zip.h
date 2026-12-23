#pragma once

// The ZIP container of an EPUB (D-83): its directory, and one entry at a time, stored or deflated.
//
// The archive is read through a ByteSource at offsets, so a book is never read whole: the directory once, then the
// entries a chapter needs. ZIP64, encryption and methods other than "stored" and "deflate" are refused; EPUBs use
// none of them.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "apps/reader/ByteSource.h"
#include "apps/reader/Inflate.h"

namespace apps {
namespace reader {

class Zip {
public:
  // The largest directory read (a book has a few hundred entries of under 100 bytes each).
  static constexpr size_t kMaxDirectory = 512 * 1024;

  enum class Error : uint8_t {
    None,
    Unreadable,    // the source gave no bytes
    NotZip,        // no end of a ZIP directory, or a directory that does not hold together
    Unsupported,   // encrypted, ZIP64, or a method other than stored or deflate
    TooLarge,      // the entry is larger than the limit
    Broken,        // the entry's data does not unpack
  };

  struct Entry {
    std::string name;
    uint16_t method = 0;
    bool encrypted = false;
    uint32_t packed = 0;
    uint32_t size = 0;
    uint32_t local = 0;   // offset of the local header
  };

  // Reads the directory. The source must outlive the Zip.
  Error open(ByteSource& source);
  const std::vector<Entry>& entries() const { return entries_; }
  // The entry with exactly this name (the first, when the directory has it twice), or nullptr. A search in a
  // sorted index: a book's package looks for every chapter by name.
  const Entry* find(std::string_view name) const;
  // Whether the entry's data can unpack to the size the directory gives: stored, the same size; deflate, at most
  // 1032 times the packed bytes (deflate's most) and at least a little less than them.
  static bool plausible(const Entry& entry);
  // The entry's bytes, unpacked, into `out` (replaced); at most `limit` bytes. What is read and unpacked is bounded
  // by the sizes the directory gives, checked against the file and against `limit` first: a damaged directory costs
  // no more memory than an entry of `limit` bytes could.
  Error read(const Entry& entry, std::string& out, size_t limit);
  // The same checks, then `stream` set up to unpack the entry a piece at a time (its size at most `limit`).
  Error stream(const Entry& entry, InflateStream& stream, uint64_t limit);

private:
  ByteSource* source_ = nullptr;
  std::vector<Entry> entries_;
  std::vector<uint32_t> byName_;   // entries_ by name, the directory's order kept among equal names
};

}  // namespace reader
}  // namespace apps
