#include "apps/reader/Hyphenator.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "apps/reader/hyphenation/PatternsCs.h"
#include "apps/reader/hyphenation/PatternsDe.h"
#include "apps/reader/hyphenation/PatternsSk.h"

namespace apps {
namespace reader {

namespace {

// One language's generated tables; the byte format is described in scripts/make_hyphenation.py.
struct Table {
  const char32_t* alphabet;
  size_t alphabetSize;
  const uint16_t* levelStarts;
  size_t levelCount;
  const uint8_t* levels;
  size_t levelsSize;
  const uint8_t* exceptions;
  size_t exceptionsSize;
  const uint8_t* trie;
  size_t trieSize;
  uint8_t leftMin;
  uint8_t rightMin;
};

template <size_t A, size_t S, size_t L, size_t E, size_t T>
constexpr Table makeTable(const char32_t (&alphabet)[A], const uint16_t (&levelStarts)[S], const uint8_t (&levels)[L],
                          const uint8_t (&exceptions)[E], const uint8_t (&trie)[T], uint8_t leftMin, uint8_t rightMin) {
  return Table{alphabet, A, levelStarts, S, levels, L, exceptions, E, trie, T, leftMin, rightMin};
}

namespace de = hyphenation::de;
namespace cs = hyphenation::cs;
namespace sk = hyphenation::sk;
constexpr Table kGerman = makeTable(de::kAlphabet, de::kLevelStarts, de::kLevels, de::kExceptions, de::kTrie,
                                    de::kLeftMin, de::kRightMin);
constexpr Table kCzech = makeTable(cs::kAlphabet, cs::kLevelStarts, cs::kLevels, cs::kExceptions, cs::kTrie,
                                   cs::kLeftMin, cs::kRightMin);
constexpr Table kSlovak = makeTable(sk::kAlphabet, sk::kLevelStarts, sk::kLevels, sk::kExceptions, sk::kTrie,
                                    sk::kLeftMin, sk::kRightMin);

const Table* tableOf(HyphenLanguage language) {
  switch (language) {
    case HyphenLanguage::German: return &kGerman;
    case HyphenLanguage::Czech: return &kCzech;
    case HyphenLanguage::Slovak: return &kSlovak;
    case HyphenLanguage::None: break;
  }
  return nullptr;
}

// The capitals of the three languages and their neighbours in Latin-1 and Latin Extended-A, mapped one to one.
// The patterns are lower case; a capital the map misses would make its word unbreakable, not wrong.
char32_t lowerCase(char32_t c) {
  if (c >= U'A' && c <= U'Z') return c + 0x20;
  // Latin-1 capitals; U+00D7 is the multiplication sign. U+00DF (sharp s) has no capital in this block.
  if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 0x20;
  if (c >= 0x100 && c <= 0x17F) {
    // In Latin Extended-A the capital comes first in each pair, but the pairs start on an odd code point in
    // U+0139..U+0148 and U+0179..U+017E (L with acute and caron, N with caron, Z with caron), and U+0130,
    // U+0131, U+0138, U+0149 and U+017F have no partner of this kind.
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? c + 1 : c;
    if (c == 0x130 || c == 0x131 || c == 0x138 || c == 0x149 || c == 0x17F) return c;
    if (c == 0x178) return 0xFF;  // Y with diaeresis; its small letter is in Latin-1
    return (c & 1) ? c : c + 1;
  }
  if (c == 0x1E9E) return 0xDF;  // the capital sharp s
  return c;
}

// The index of a letter in the alphabet, or -1. Index 0 is the dot of the word's ends, never a letter of a word.
int indexOf(const Table& t, char32_t c) {
  size_t lo = 1, hi = t.alphabetSize;
  while (lo < hi) {
    const size_t mid = (lo + hi) / 2;
    if (t.alphabet[mid] < c) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  return (lo < t.alphabetSize && t.alphabet[lo] == c) ? static_cast<int>(lo) : -1;
}

// Unsigned LEB128. The tables are generated and checked, but a read never leaves them even if one were damaged.
bool readVarint(const uint8_t* data, size_t size, size_t& p, size_t& value) {
  value = 0;
  for (unsigned shift = 0; shift < 28; shift += 7) {
    if (p >= size) return false;
    const uint8_t byte = data[p++];
    value |= static_cast<size_t>(byte & 0x7F) << shift;
    if (!(byte & 0x80)) return true;
  }
  return false;
}

void applyLevels(const Table& t, size_t index, size_t start, std::vector<uint8_t>& points) {
  if (index >= t.levelCount) return;
  size_t q = t.levelStarts[index];
  if (q >= t.levelsSize) return;
  const size_t pairs = t.levels[q++];
  for (size_t k = 0; k < pairs && q < t.levelsSize; ++k, ++q) {
    const size_t at = start + (t.levels[q] >> 4);
    const uint8_t level = t.levels[q] & 0x0F;
    if (at < points.size() && points[at] < level) points[at] = level;
  }
}

// Every pattern that starts at codes[start]: one walk down the trie, raising the levels each one carries.
void matchFrom(const Table& t, const std::vector<uint8_t>& codes, size_t start, std::vector<uint8_t>& points) {
  size_t p = 0;  // the first sibling of the level the walk is on; the root's children start the trie
  for (size_t j = start; j < codes.size(); ++j) {
    uint8_t head = 0;
    for (;;) {
      if (p >= t.trieSize) return;
      head = t.trie[p++];
      const bool last = head & 0x40;
      size_t skip = 0;
      if (!last && !readVarint(t.trie, t.trieSize, p, skip)) return;
      const uint8_t letter = head & 0x3F;
      if (letter == codes[j]) break;
      // Siblings are sorted by letter: past the letter wanted, it is not there.
      if (last || letter > codes[j]) return;
      p += skip;
    }
    bool hasChildren = true;
    if (head & 0x80) {
      size_t value = 0;
      if (!readVarint(t.trie, t.trieSize, p, value)) return;
      hasChildren = value & 1;
      applyLevels(t, value >> 1, start, points);
    }
    if (!hasChildren) return;
  }
}

// A word of the table's exception list: its letters and its breaks replace the patterns.
bool exceptionBreaks(const Table& t, const std::vector<uint8_t>& codes, std::vector<bool>& breaks) {
  const size_t n = codes.size() - 2;
  size_t p = 0;
  while (p < t.exceptionsSize && t.exceptions[p] != 0) {
    const size_t length = t.exceptions[p];
    const size_t maskBytes = (length + 7) / 8;
    const size_t letters = p + 1;
    const size_t mask = letters + length;
    if (mask + maskBytes > t.exceptionsSize) return false;
    bool same = length == n;
    for (size_t i = 0; same && i < n; ++i) same = t.exceptions[letters + i] == codes[i + 1];
    if (same) {
      for (size_t i = 0; i < n; ++i) breaks[i] = (t.exceptions[mask + i / 8] >> (i % 8)) & 1;
      return true;
    }
    p = mask + maskBytes;
  }
  return false;
}

}  // namespace

HyphenLanguage hyphenLanguage(std::string_view tag) {
  // The primary subtag decides; a region or a script after it does not change the patterns.
  const size_t end = tag.find_first_of("-_");
  const std::string_view primary = tag.substr(0, end);
  if (primary.size() != 2) return HyphenLanguage::None;
  std::string code;
  for (char c : primary) code += (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 0x20) : c;
  if (code == "de") return HyphenLanguage::German;
  if (code == "cs") return HyphenLanguage::Czech;
  if (code == "sk") return HyphenLanguage::Slovak;
  return HyphenLanguage::None;
}

std::vector<bool> hyphenate(HyphenLanguage language, std::u32string_view word) {
  const size_t n = word.size();
  std::vector<bool> breaks(n, false);
  const Table* table = tableOf(language);
  if (!table || n < static_cast<size_t>(table->leftMin) + table->rightMin) return breaks;
  const Table& t = *table;

  // The word as alphabet indices between two dots (index 0), the form the patterns are written for.
  std::vector<uint8_t> codes(n + 2, 0);
  for (size_t i = 0; i < n; ++i) {
    const int index = indexOf(t, lowerCase(word[i]));
    if (index < 0) return breaks;
    codes[i + 1] = static_cast<uint8_t>(index);
  }

  if (!exceptionBreaks(t, codes, breaks)) {
    // points[k] is the level between codes[k - 1] and codes[k]; the place after letter i is points[i + 2].
    std::vector<uint8_t> points(codes.size() + 1, 0);
    for (size_t start = 0; start < codes.size(); ++start) matchFrom(t, codes, start, points);
    for (size_t i = 0; i < n; ++i) breaks[i] = points[i + 2] & 1;
  }
  // The minimums hold for the exceptions too, as in TeX.
  for (size_t i = 0; i < n; ++i) {
    if (i + 1 < t.leftMin || n - (i + 1) < t.rightMin) breaks[i] = false;
  }
  return breaks;
}

}  // namespace reader
}  // namespace apps
