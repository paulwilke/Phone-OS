#pragma once

// Unpacking a raw DEFLATE stream (RFC 1951), the way a ZIP file, and so an EPUB, stores its entries (D-83).
//
// Our own, small and slow-but-sure decoder (canonical Huffman codes read bit by bit), so that the same code runs on
// the host and on the device and every byte of an EPUB is unpacked by code that the host tests cover.
//
// InflateStream unpacks a piece at a time: it reads the packed bytes as it needs them, in blocks of kInputBlock,
// and keeps only the last 32 KB it unpacked (all that a later piece may copy from). It may stop after any piece
// and be copied: a copy goes on from that point later, which is how a chapter of several megabytes is read part by
// part with the memory of a few parts (Epub.h). A stored entry (no compression) goes through it too.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "apps/reader/ByteSource.h"

namespace apps {
namespace reader {

enum class InflateResult : unsigned char {
  Ok,
  Broken,     // the stream is not valid DEFLATE, or ends early
  TooLarge,   // the output would be longer than the limit
};

class InflateStream {
public:
  static constexpr size_t kInputBlock = 16 * 1024;
  static constexpr size_t kWindow = 32 * 1024;   // the furthest back DEFLATE copies from

  // The packed bytes [offset, offset + packed) of `source`, unpacking to at most `size` bytes; `stored`: they are
  // the bytes themselves. The source must outlive the stream and its copies.
  void begin(ByteSource& source, uint64_t offset, uint64_t packed, uint64_t size, bool stored);
  // Unpacks at least `want` more bytes, fewer only at the end, and appends them to `out`. A piece may come out a
  // few hundred bytes longer than asked (a copy is not split). Broken once more than `inputLimit` packed bytes
  // (counted from the stream's start, as consumed()) would be taken: data that unpacks to far less than it takes
  // (a run of empty blocks) is damaged, and is not read to its end.
  InflateResult more(std::string& out, size_t want, uint64_t inputLimit = UINT64_MAX);
  // The packed bytes taken so far (the source is read ahead by at most kInputBlock more).
  uint64_t consumed() const { return inputStart_ + inputPos_; }
  // The last block has ended.
  bool finished() const { return mode_ == Mode::Done; }
  uint64_t produced() const { return produced_; }
  // The source did not give bytes it has (a card that failed), as opposed to a stream that is damaged.
  bool unreadable() const { return unreadable_; }
  // A copy to go on from later, without the input read ahead (it is read again when needed).
  InflateStream mark() const;
  // The bytes the stream holds, its window and its read-ahead: at most 2 * kWindow + kInputBlock, however long
  // the stream.
  size_t held() const { return window_.size() + input_.size(); }

private:
  enum class Mode : uint8_t { Header, Stored, Codes, Raw, Done };
  // A canonical Huffman code: how many codes of each length, and the symbols in code order.
  struct Huffman {
    uint16_t count[16];
    uint16_t symbol[288];   // the fixed code has 288 literal/length symbols, two of them unused
  };
  // The two codes of a block, 1.2 KB: on the heap, not in the stream, so that a stream (and the book, the archive
  // and the cursor that hold one) is small on the loop task's stack. Copied with the stream.
  struct Codes {
    Huffman lit{};
    Huffman dist{};
  };
  class HeapCodes {
  public:
    HeapCodes() : p_(new Codes()) {}
    HeapCodes(const HeapCodes& other) : p_(new Codes(*other.p_)) {}
    HeapCodes& operator=(const HeapCodes& other) {
      *p_ = *other.p_;
      return *this;
    }
    Codes* operator->() const { return p_.get(); }

  private:
    std::unique_ptr<Codes> p_;
  };

  bool take(int n, uint32_t& value);
  bool byte(uint8_t& value);
  int decode(const Huffman& h);
  static bool build(Huffman& h, const uint8_t* lengths, int n);
  InflateResult header();
  InflateResult dynamicTables();
  void emit(char c);

  ByteSource* source_ = nullptr;
  uint64_t offset_ = 0;
  uint64_t packed_ = 0;
  uint64_t size_ = 0;
  std::string input_;        // packed bytes read ahead
  size_t inputPos_ = 0;      // the next byte of input_
  uint64_t inputStart_ = 0;  // where input_ starts, from offset_
  uint32_t bits_ = 0;        // bits taken from the input and not used yet, the first in the lowest place
  int have_ = 0;
  Mode mode_ = Mode::Header;
  bool last_ = false;        // the block being read is the last
  bool unreadable_ = false;
  uint32_t storedLeft_ = 0;
  uint64_t produced_ = 0;
  std::string window_;       // the last bytes unpacked: at least kWindow of them, at most twice that
  std::string* out_ = nullptr;
  HeapCodes codes_;
};

// Unpacks `in` into `out` (replaced). At most `limit` bytes are written.
InflateResult inflate(std::string_view in, std::string& out, size_t limit);

}  // namespace reader
}  // namespace apps
