#include "apps/reader/Inflate.h"

#include <cstdint>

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

// A canonical Huffman code: how many codes of each length, and the symbols in code order.
struct Huffman {
  uint16_t count[kMaxBits + 1];
  uint16_t symbol[288];   // the fixed code has 288 literal/length symbols, two of them unused
};

class Bits {
public:
  explicit Bits(std::string_view in) : in_(in) {}

  // `n` bits, first bit in the lowest place; false when the input ends.
  bool take(int n, uint32_t& value) {
    while (have_ < n) {
      if (pos_ >= in_.size()) return false;
      buffer_ |= (uint32_t)(uint8_t)in_[pos_++] << have_;
      have_ += 8;
    }
    value = buffer_ & ((1u << n) - 1);
    buffer_ >>= n;
    have_ -= n;
    return true;
  }
  // A stored block starts at the next byte.
  void align() {
    buffer_ = 0;
    have_ = 0;
  }
  bool bytes(size_t n, std::string_view& out) {
    if (in_.size() - pos_ < n) return false;
    out = in_.substr(pos_, n);
    pos_ += n;
    return true;
  }

  // One symbol of `h`, read a bit at a time: Huffman codes are stored first bit first.
  int decode(const Huffman& h) {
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

private:
  std::string_view in_;
  size_t pos_ = 0;
  uint32_t buffer_ = 0;
  int have_ = 0;
};

// Builds `h` from the code lengths; false for a set of lengths that oversubscribes the code space. An incomplete
// code is allowed (RFC 1951 permits it for a single distance code); a missing code is caught when decoded.
bool build(Huffman& h, const uint8_t* lengths, int n) {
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

class Inflater {
public:
  Inflater(std::string_view in, std::string& out, size_t limit) : bits_(in), out_(out), limit_(limit) {}

  InflateResult run() {
    out_.clear();
    uint32_t last = 0;
    do {
      uint32_t type;
      if (!bits_.take(1, last) || !bits_.take(2, type)) return InflateResult::Broken;
      InflateResult r = InflateResult::Broken;
      if (type == 0) r = stored();
      else if (type == 1) r = fixed();
      else if (type == 2) r = dynamic();
      if (r != InflateResult::Ok) return r;
    } while (!last);
    return InflateResult::Ok;
  }

private:
  InflateResult stored() {
    bits_.align();
    std::string_view head;
    if (!bits_.bytes(4, head)) return InflateResult::Broken;
    const uint32_t len = (uint8_t)head[0] | (uint32_t)(uint8_t)head[1] << 8;
    const uint32_t nlen = (uint8_t)head[2] | (uint32_t)(uint8_t)head[3] << 8;
    if ((len ^ 0xFFFF) != nlen) return InflateResult::Broken;
    std::string_view data;
    if (!bits_.bytes(len, data)) return InflateResult::Broken;
    if (out_.size() + len > limit_) return InflateResult::TooLarge;
    out_.append(data.data(), data.size());
    return InflateResult::Ok;
  }

  InflateResult fixed() {
    uint8_t lengths[288 + kMaxDist];
    int s = 0;
    for (; s < 144; ++s) lengths[s] = 8;
    for (; s < 256; ++s) lengths[s] = 9;
    for (; s < 280; ++s) lengths[s] = 7;
    for (; s < 288; ++s) lengths[s] = 8;
    build(lit_, lengths, 288);
    for (int d = 0; d < kMaxDist; ++d) lengths[d] = 5;
    build(dist_, lengths, kMaxDist);
    return codes();
  }

  InflateResult dynamic() {
    static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint32_t nlen, ndist, ncode;
    if (!bits_.take(5, nlen) || !bits_.take(5, ndist) || !bits_.take(4, ncode)) return InflateResult::Broken;
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > kMaxLitLen || ndist > kMaxDist) return InflateResult::Broken;
    uint8_t lengths[kMaxLitLen + kMaxDist] = {};
    for (uint32_t i = 0; i < ncode; ++i) {
      uint32_t v;
      if (!bits_.take(3, v)) return InflateResult::Broken;
      lengths[kOrder[i]] = (uint8_t)v;
    }
    Huffman lencode;
    if (!build(lencode, lengths, 19)) return InflateResult::Broken;
    uint32_t index = 0;
    while (index < nlen + ndist) {
      const int symbol = bits_.decode(lencode);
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
        if (!bits_.take(2, repeat)) return InflateResult::Broken;
        repeat += 3;
      } else if (symbol == 17) {
        if (!bits_.take(3, repeat)) return InflateResult::Broken;
        repeat += 3;
      } else {
        if (!bits_.take(7, repeat)) return InflateResult::Broken;
        repeat += 11;
      }
      if (index + repeat > nlen + ndist) return InflateResult::Broken;
      while (repeat--) lengths[index++] = value;
    }
    if (lengths[256] == 0) return InflateResult::Broken;   // no end-of-block code
    if (!build(lit_, lengths, (int)nlen) || !build(dist_, lengths + nlen, (int)ndist)) return InflateResult::Broken;
    return codes();
  }

  InflateResult codes() {
    for (;;) {
      const int symbol = bits_.decode(lit_);
      if (symbol < 0) return InflateResult::Broken;
      if (symbol < 256) {
        if (out_.size() >= limit_) return InflateResult::TooLarge;
        out_.push_back((char)symbol);
        continue;
      }
      if (symbol == 256) return InflateResult::Ok;
      const int l = symbol - 257;
      if (l >= 29) return InflateResult::Broken;
      uint32_t extra;
      if (!bits_.take(kLenExtra[l], extra)) return InflateResult::Broken;
      const size_t len = kLenBase[l] + extra;
      const int d = bits_.decode(dist_);
      if (d < 0 || d >= kMaxDist) return InflateResult::Broken;
      if (!bits_.take(kDistExtra[d], extra)) return InflateResult::Broken;
      const size_t dist = kDistBase[d] + extra;
      if (dist > out_.size()) return InflateResult::Broken;
      if (out_.size() + len > limit_) return InflateResult::TooLarge;
      // The copy may overlap what it writes (a distance shorter than the length repeats a pattern).
      size_t from = out_.size() - dist;
      for (size_t i = 0; i < len; ++i) out_.push_back(out_[from + i]);
    }
  }

  Bits bits_;
  std::string& out_;
  size_t limit_;
  Huffman lit_;
  Huffman dist_;
};

}  // namespace

InflateResult inflate(std::string_view in, std::string& out, size_t limit) {
  return Inflater(in, out, limit).run();
}

}  // namespace reader
}  // namespace apps
