#include "apps/reader/Inflate.h"

namespace apps {
namespace reader {

namespace {

constexpr int kMaxBits = 15;        // the longest code DEFLATE allows
constexpr int kMaxLitLen = 286;     // literal/length codes
constexpr int kMaxDist = 30;        // distance codes

// The lengths and distances of RFC 1951, 3.2.5: a base and the number of extra bits.
constexpr uint16_t kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// A string as a source, for inflate() on bytes already in memory.
class ViewSource : public ByteSource {
public:
  explicit ViewSource(std::string_view bytes) : bytes_(bytes) {}
  int64_t size() override { return (int64_t)bytes_.size(); }
  bool read(uint64_t offset, size_t n, std::string& out) override {
    if (offset > bytes_.size() || bytes_.size() - offset < n) return false;
    out.assign(bytes_.data() + offset, n);
    return true;
  }

private:
  std::string_view bytes_;
};

}  // namespace

void InflateStream::begin(ByteSource& source, uint64_t offset, uint64_t packed, uint64_t size, bool stored) {
  *this = InflateStream();
  source_ = &source;
  offset_ = offset;
  packed_ = packed;
  size_ = size;
  mode_ = stored ? Mode::Raw : Mode::Header;
}

InflateStream InflateStream::mark() const {
  InflateStream copy;
  copy.source_ = source_;
  copy.offset_ = offset_;
  copy.packed_ = packed_;
  copy.size_ = size_;
  copy.inputStart_ = inputStart_ + inputPos_;   // the read-ahead is left out and read again
  copy.bits_ = bits_;
  copy.have_ = have_;
  copy.mode_ = mode_;
  copy.last_ = last_;
  copy.storedLeft_ = storedLeft_;
  copy.produced_ = produced_;
  copy.window_ = window_.size() > kWindow ? window_.substr(window_.size() - kWindow) : window_;
  copy.codes_ = codes_;
  return copy;
}

bool InflateStream::byte(uint8_t& value) {
  if (inputPos_ >= input_.size()) {
    const uint64_t next = inputStart_ + input_.size();
    if (!source_ || next >= packed_) return false;
    const size_t n = (size_t)(packed_ - next < kInputBlock ? packed_ - next : kInputBlock);
    std::string block;
    if (!source_->read(offset_ + next, n, block) || block.size() != n) {
      unreadable_ = true;
      return false;
    }
    input_ = std::move(block);
    inputStart_ = next;
    inputPos_ = 0;
  }
  value = (uint8_t)input_[inputPos_++];
  return true;
}

// `n` bits, first bit in the lowest place; false when the input ends.
bool InflateStream::take(int n, uint32_t& value) {
  while (have_ < n) {
    uint8_t b;
    if (!byte(b)) return false;
    bits_ |= (uint32_t)b << have_;
    have_ += 8;
  }
  value = n == 0 ? 0 : bits_ & ((1u << n) - 1);
  bits_ = n == 32 ? 0 : bits_ >> n;
  have_ -= n;
  return true;
}

// One symbol of `h`, read a bit at a time: Huffman codes are stored first bit first.
int InflateStream::decode(const Huffman& h) {
  int code = 0, first = 0, index = 0;
  for (int len = 1; len <= kMaxBits; ++len) {
    uint32_t bit;
    if (!take(1, bit)) return -1;
    code |= (int)bit;
    const int count = h.count[len];
    if (code - count < first) return h.symbol[index + (code - first)];
    index += count;
    first += count;
    first <<= 1;
    code <<= 1;
  }
  return -1;   // a code no length gives: the table was incomplete
}

// Builds `h` from the code lengths; false for a set of lengths that oversubscribes the code space. An incomplete
// code is allowed (RFC 1951 permits it for a single distance code); a missing code is caught when decoded.
bool InflateStream::build(Huffman& h, const uint8_t* lengths, int n) {
  for (int len = 0; len <= kMaxBits; ++len) h.count[len] = 0;
  for (int s = 0; s < n; ++s) h.count[lengths[s]]++;
  if (h.count[0] == n) return true;   // no codes: only an error if one is used
  int left = 1;
  for (int len = 1; len <= kMaxBits; ++len) {
    left <<= 1;
    left -= h.count[len];
    if (left < 0) return false;
  }
  uint16_t offs[kMaxBits + 1];
  offs[1] = 0;
  for (int len = 1; len < kMaxBits; ++len) offs[len + 1] = offs[len] + h.count[len];
  for (int s = 0; s < n; ++s)
    if (lengths[s] != 0) h.symbol[offs[lengths[s]]++] = (uint16_t)s;
  return true;
}

void InflateStream::emit(char c) {
  out_->push_back(c);
  window_.push_back(c);
  ++produced_;
  if (window_.size() >= 2 * kWindow) window_.erase(0, window_.size() - kWindow);
}

InflateResult InflateStream::header() {
  if (last_) {
    mode_ = Mode::Done;
    return InflateResult::Ok;
  }
  uint32_t last, type;
  if (!take(1, last) || !take(2, type)) return InflateResult::Broken;
  last_ = last != 0;
  if (type == 0) {
    bits_ = 0;   // a stored block starts at the next byte
    have_ = 0;
    uint8_t h[4];
    for (uint8_t& b : h)
      if (!byte(b)) return InflateResult::Broken;
    const uint32_t len = h[0] | (uint32_t)h[1] << 8;
    const uint32_t nlen = h[2] | (uint32_t)h[3] << 8;
    if ((len ^ 0xFFFF) != nlen) return InflateResult::Broken;
    storedLeft_ = len;
    mode_ = Mode::Stored;
    return InflateResult::Ok;
  }
  if (type == 1) {
    uint8_t lengths[288];
    int s = 0;
    for (; s < 144; ++s) lengths[s] = 8;
    for (; s < 256; ++s) lengths[s] = 9;
    for (; s < 280; ++s) lengths[s] = 7;
    for (; s < 288; ++s) lengths[s] = 8;
    build(codes_->lit, lengths, 288);
    for (int d = 0; d < kMaxDist; ++d) lengths[d] = 5;
    build(codes_->dist, lengths, kMaxDist);
    mode_ = Mode::Codes;
    return InflateResult::Ok;
  }
  if (type == 2) return dynamicTables();
  return InflateResult::Broken;
}

InflateResult InflateStream::dynamicTables() {
  static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  uint32_t nlen, ndist, ncode;
  if (!take(5, nlen) || !take(5, ndist) || !take(4, ncode)) return InflateResult::Broken;
  nlen += 257;
  ndist += 1;
  ncode += 4;
  if (nlen > kMaxLitLen || ndist > kMaxDist) return InflateResult::Broken;
  uint8_t lengths[kMaxLitLen + kMaxDist] = {};
  for (uint32_t i = 0; i < ncode; ++i) {
    uint32_t v;
    if (!take(3, v)) return InflateResult::Broken;
    lengths[kOrder[i]] = (uint8_t)v;
  }
  // The code of the code lengths is kept where the distance code goes: that is built from them last.
  Huffman& lencode = codes_->dist;
  if (!build(lencode, lengths, 19)) return InflateResult::Broken;
  uint32_t index = 0;
  while (index < nlen + ndist) {
    const int symbol = decode(lencode);
    if (symbol < 0) return InflateResult::Broken;
    if (symbol < 16) {
      lengths[index++] = (uint8_t)symbol;
      continue;
    }
    uint8_t value = 0;
    uint32_t repeat;
    if (symbol == 16) {
      if (index == 0) return InflateResult::Broken;
      value = lengths[index - 1];
      if (!take(2, repeat)) return InflateResult::Broken;
      repeat += 3;
    } else if (symbol == 17) {
      if (!take(3, repeat)) return InflateResult::Broken;
      repeat += 3;
    } else {
      if (!take(7, repeat)) return InflateResult::Broken;
      repeat += 11;
    }
    if (index + repeat > nlen + ndist) return InflateResult::Broken;
    while (repeat--) lengths[index++] = value;
  }
  if (lengths[256] == 0) return InflateResult::Broken;   // no end-of-block code
  if (!build(codes_->lit, lengths, (int)nlen) || !build(codes_->dist, lengths + nlen, (int)ndist)) return InflateResult::Broken;
  mode_ = Mode::Codes;
  return InflateResult::Ok;
}

InflateResult InflateStream::more(std::string& out, size_t want, uint64_t inputLimit) {
  out_ = &out;
  const uint64_t goal = produced_ + want;
  while (produced_ < goal) {
    if (consumed() > inputLimit) return InflateResult::Broken;
    switch (mode_) {
      case Mode::Done: return InflateResult::Ok;
      case Mode::Raw: {
        // A stored entry: the bytes themselves, as many as the size says.
        if (produced_ >= size_) {
          mode_ = Mode::Done;
          return InflateResult::Ok;
        }
        uint8_t b;
        if (!byte(b)) return InflateResult::Broken;
        emit((char)b);
        break;
      }
      case Mode::Header: {
        const InflateResult r = header();
        if (r != InflateResult::Ok) return r;
        break;
      }
      case Mode::Stored: {
        if (storedLeft_ == 0) {
          mode_ = Mode::Header;
          break;
        }
        if (produced_ >= size_) return InflateResult::TooLarge;
        uint8_t b;
        if (!byte(b)) return InflateResult::Broken;
        emit((char)b);
        --storedLeft_;
        break;
      }
      case Mode::Codes: {
        const int symbol = decode(codes_->lit);
        if (symbol < 0) return InflateResult::Broken;
        if (symbol < 256) {
          if (produced_ >= size_) return InflateResult::TooLarge;
          emit((char)symbol);
          break;
        }
        if (symbol == 256) {
          mode_ = Mode::Header;
          break;
        }
        const int l = symbol - 257;
        if (l >= 29) return InflateResult::Broken;
        uint32_t extra;
        if (!take(kLenExtra[l], extra)) return InflateResult::Broken;
        const size_t len = kLenBase[l] + extra;
        const int d = decode(codes_->dist);
        if (d < 0 || d >= kMaxDist) return InflateResult::Broken;
        if (!take(kDistExtra[d], extra)) return InflateResult::Broken;
        const size_t dist = kDistBase[d] + extra;
        if (dist > window_.size()) return InflateResult::Broken;
        if (produced_ + len > size_) return InflateResult::TooLarge;
        // The copy may overlap what it writes (a distance shorter than the length repeats a pattern).
        for (size_t i = 0; i < len; ++i) emit(window_[window_.size() - dist]);
        break;
      }
    }
  }
  return InflateResult::Ok;
}

InflateResult inflate(std::string_view in, std::string& out, size_t limit) {
  out.clear();
  ViewSource source(in);
  InflateStream stream;
  stream.begin(source, 0, in.size(), limit, false);
  for (;;) {
    const InflateResult r = stream.more(out, InflateStream::kInputBlock * 4);
    if (r != InflateResult::Ok) return r;
    if (stream.finished()) return InflateResult::Ok;
  }
}

}  // namespace reader
}  // namespace apps
