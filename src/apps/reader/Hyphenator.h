#pragma once

// Where a word may be broken at the end of a line, by Liang's patterns (the TeX hyphenation patterns of German,
// Czech and Slovak, generated into src/apps/reader/hyphenation/ by scripts/make_hyphenation.py).
// docs/apps/hyphenation.md describes the tables, the sources and the edge cases.

#include <cstdint>
#include <string_view>
#include <vector>

namespace apps {
namespace reader {

enum class HyphenLanguage : uint8_t { None, German, Czech, Slovak };

// A language from a BCP 47 tag or an interface language code ("de", "de-DE", "de-AT", "cs", "sk-SK", also with
// an underscore and in any case); None otherwise.
HyphenLanguage hyphenLanguage(std::string_view tag);

// Where `word` may be broken: the result has word.size() entries, and entry i is true when a hyphen may stand
// after code point i. `word` is the letters of one word, any case; the caller strips punctuation and digits.
// Honours the language's minimum letters before and after a break (German 2 and 2, Czech 2 and 3, Slovak 2 and
// 3). None, or a word with a character outside the patterns' alphabet, gives no breaks.
std::vector<bool> hyphenate(HyphenLanguage language, std::u32string_view word);

}  // namespace reader
}  // namespace apps
