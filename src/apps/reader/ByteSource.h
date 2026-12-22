#pragma once

// Bytes of a file at offsets (D-83): a book in the reader's folder on the card, or a string in a test.

#include <cstddef>
#include <cstdint>
#include <string>

namespace apps {
namespace reader {

class ByteSource {
public:
  virtual ~ByteSource() = default;
  virtual int64_t size() = 0;   // -1: unreadable
  // Exactly `n` bytes at `offset` into `out` (replaced); false when they are not there.
  virtual bool read(uint64_t offset, size_t n, std::string& out) = 0;
};

}  // namespace reader
}  // namespace apps
