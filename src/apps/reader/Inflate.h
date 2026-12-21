#pragma once

// Unpacking a raw DEFLATE stream (RFC 1951), the way a ZIP file, and so an EPUB, stores its entries (D-82).
//
// Our own, small and slow-but-sure decoder (canonical Huffman codes read bit by bit), so that the same code runs on
// the host and on the device and every byte of an EPUB is unpacked by code that the host tests cover. A chapter of
// a book is tens to a few hundred kilobytes; at a few megabytes a second that is well under the loop's budget.

#include <cstddef>
#include <string>
#include <string_view>

namespace apps {
namespace reader {

enum class InflateResult : unsigned char {
  Ok,
  Broken,     // the stream is not valid DEFLATE, or ends early
  TooLarge,   // the output would be longer than the limit
};

// Unpacks `in` into `out` (replaced). At most `limit` bytes are written.
InflateResult inflate(std::string_view in, std::string& out, size_t limit);

}  // namespace reader
}  // namespace apps
