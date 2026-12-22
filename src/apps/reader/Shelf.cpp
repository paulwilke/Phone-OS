#include "apps/reader/Shelf.h"

#include <algorithm>
#include <cstdlib>

#include "apps/reader/Book.h"
#include "apps/reader/Xml.h"
#include "ui/Text.h"

namespace apps {
namespace reader {

namespace {

constexpr size_t kMaxStateFile = 96 * 1024;

std::vector<std::string> split(const std::string& line, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (;;) {
    const size_t at = line.find(sep, start);
    out.push_back(line.substr(start, at == std::string::npos ? std::string::npos : at - start));
    if (at == std::string::npos) return out;
    start = at + 1;
  }
}

bool number(const std::string& s, uint64_t& out) {
  if (s.empty() || s.size() > 19) return false;
  out = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    out = out * 10 + (uint64_t)(c - '0');
  }
  return true;
}

// A title as the state file can hold it: no tab, no line end, not too long.
std::string clean(const std::string& title) {
  std::string out;
  for (char c : title) out += (c == '\t' || c == '\n' || c == '\r' || c == '\v') ? ' ' : c;
  if (out.size() > 200) {
    size_t cut = 200;
    while (cut > 0 && ((uint8_t)out[cut] & 0xC0) == 0x80) --cut;   // not inside a character
    out.resize(cut);
  }
  return out;
}

// Lower case for sorting: ASCII and the Latin-1 capitals; enough to put "apfel" next to "Apfel".
std::string sortKey(const std::string& s) {
  std::string out;
  for (size_t pos = 0; pos < s.size();) {
    uint32_t cp = ui::text::decode(s, pos);
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7)) cp += 32;
    xml::appendUtf8(out, cp);
  }
  return out;
}

// Small letters for capitals, for comparing titles: ASCII, Latin-1 and Latin Extended-A (Č, Ř, Š, Ž, Ľ, Ŕ ...).
std::string foldCase(const std::string& s) {
  std::string out;
  for (size_t pos = 0; pos < s.size();) {
    uint32_t cp = ui::text::decode(s, pos);
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7)) cp += 32;
    else if (((cp >= 0x100 && cp <= 0x137) || (cp >= 0x14A && cp <= 0x177)) && cp % 2 == 0) cp += 1;
    else if (((cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E)) && cp % 2 == 1) cp += 1;
    xml::appendUtf8(out, cp);
  }
  return out;
}

// The letters of a name, to see whether a file is named after its book's title: case aside, accents aside (a file
// named "dasenka" for the Czech title with its accents), the three umlauts as "ae", "oe", "ue" with `umlautAsE` (a
// file named "erlkoenig") and the sharp s as "ss", spaces, dashes and other marks left out. Letters of other scripts
// stay as they are.
std::string nameKey(const std::string& s, bool umlautAsE) {
  static const char kLatin1[] = "aaaaaa?ceeeeiiii?nooooo??uuuuy??aaaaaa?ceeeeiiii?nooooo??uuuuy?y";   // U+00C0..
  static const char kExtendedA[] =                                                                   // U+0100..
      "aaaaaaccccccccdd??eeeeeeeeeegggggggghh??iiiiiiiii???jjkk?llllll????nnnnnn???oooooo??rrrrrrsssssssstttt??uuuuu"
      "uuuuuuuwwyyyzzzzzz?";
  static_assert(sizeof(kLatin1) == 0x40 + 1 && sizeof(kExtendedA) == 0x80 + 1, "a letter for each code point");
  std::string out;
  const std::string folded = foldCase(s);
  for (size_t pos = 0; pos < folded.size();) {
    const uint32_t cp = ui::text::decode(folded, pos);
    if ((cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9')) {
      out += (char)cp;
    } else if (cp == 0xDF) {
      out += "ss";
    } else if (umlautAsE && (cp == 0xE4 || cp == 0xF6 || cp == 0xFC)) {
      out += cp == 0xE4 ? "ae" : cp == 0xF6 ? "oe" : "ue";
    } else if (cp >= 0xC0 && cp < 0x180) {
      const char base = cp < 0x100 ? kLatin1[cp - 0xC0] : kExtendedA[cp - 0x100];
      if (base != '?') out += base;
      else if (cp != 0xD7 && cp != 0xF7) xml::appendUtf8(out, cp);
    } else if (cp >= 0x180) {
      xml::appendUtf8(out, cp);
    }
  }
  return out;
}

// The capital of a small letter of ASCII, Latin-1 and Latin Extended-A (foldCase's other way); any other as it is.
uint32_t upper(uint32_t cp) {
  if (cp == 0x131) return 'I';   // the dotless i (Turkish), whose neighbour 0x130 is the dotted capital
  if ((cp >= 'a' && cp <= 'z') || (cp >= 0xE0 && cp <= 0xFE && cp != 0xF7)) return cp - 32;
  if (((cp >= 0x101 && cp <= 0x137) || (cp >= 0x14B && cp <= 0x177)) && cp % 2 == 1) return cp - 1;
  if (((cp >= 0x13A && cp <= 0x148) || (cp >= 0x17A && cp <= 0x17E)) && cp % 2 == 0) return cp - 1;
  return cp;
}

// A letter and a combining mark as one character, for the letters the fonts have.
uint32_t compose(uint32_t base, uint32_t mark) {
  struct Pair {
    uint32_t base, mark, composed;
  };
  static constexpr Pair kPairs[] = {
      {'a', 0x308, 0xE4},  {'o', 0x308, 0xF6},  {'u', 0x308, 0xFC},  {'A', 0x308, 0xC4},  {'O', 0x308, 0xD6},
      {'U', 0x308, 0xDC},  {'e', 0x308, 0xEB},  {'i', 0x308, 0xEF},  {'a', 0x301, 0xE1},  {'e', 0x301, 0xE9},
      {'i', 0x301, 0xED},  {'o', 0x301, 0xF3},  {'u', 0x301, 0xFA},  {'y', 0x301, 0xFD},  {'A', 0x301, 0xC1},
      {'E', 0x301, 0xC9},  {'I', 0x301, 0xCD},  {'O', 0x301, 0xD3},  {'U', 0x301, 0xDA},  {'Y', 0x301, 0xDD},
      {'l', 0x301, 0x13A}, {'L', 0x301, 0x139}, {'r', 0x301, 0x155}, {'R', 0x301, 0x154}, {'a', 0x300, 0xE0},
      {'e', 0x300, 0xE8},  {'c', 0x327, 0xE7},  {'o', 0x302, 0xF4},  {'e', 0x302, 0xEA},  {'a', 0x302, 0xE2},
      {'c', 0x30C, 0x10D}, {'C', 0x30C, 0x10C}, {'d', 0x30C, 0x10F}, {'D', 0x30C, 0x10E}, {'e', 0x30C, 0x11B},
      {'E', 0x30C, 0x11A}, {'n', 0x30C, 0x148}, {'N', 0x30C, 0x147}, {'r', 0x30C, 0x159}, {'R', 0x30C, 0x158},
      {'s', 0x30C, 0x161}, {'S', 0x30C, 0x160}, {'t', 0x30C, 0x165}, {'T', 0x30C, 0x164}, {'z', 0x30C, 0x17E},
      {'Z', 0x30C, 0x17D}, {'l', 0x30C, 0x13E}, {'L', 0x30C, 0x13D}, {'u', 0x30A, 0x16F}, {'a', 0x30A, 0xE5},
      {'A', 0x30A, 0xC5},  {'n', 0x303, 0xF1},  {'N', 0x303, 0xD1},
  };
  for (const Pair& p : kPairs)
    if (p.base == base && p.mark == mark) return p.composed;
  return 0;
}

}  // namespace

std::string Shelf::displayName(const std::string& fileName, bool withExtension) {
  std::string stem = fileName;
  const size_t dot = stem.rfind('.');
  if (!withExtension && dot != std::string::npos && dot > 0) stem.resize(dot);
  std::u32string cps;
  for (size_t pos = 0; pos < stem.size();) {
    const uint32_t cp = ui::text::decode(stem, pos);
    if (!cps.empty() && cp >= 0x300 && cp < 0x370) {
      const uint32_t joined = compose(cps.back(), cp);
      if (joined) cps.back() = joined;
      continue;   // a mark without its composed letter is left out rather than drawn as a box
    }
    cps.push_back(cp == '_' ? ' ' : cp);
  }
  std::string out;
  for (uint32_t cp : cps) xml::appendUtf8(out, cp);
  return out;
}

std::string Shelf::fileTitle(const std::string& fileName) {
  std::string name = displayName(fileName);
  for (char& c : name)
    if (c == '-') c = ' ';
  size_t pos = 0;
  const uint32_t first = name.empty() ? 0 : ui::text::decode(name, pos);
  if (!first) return name;
  std::string out;
  xml::appendUtf8(out, upper(first));
  return out + name.substr(pos);
}

std::vector<std::string> Shelf::labels(const std::vector<ShelfBook>& books) {
  std::vector<std::string> titles, keys, stems;
  for (const ShelfBook& b : books) {
    titles.push_back(b.title.empty() ? displayName(b.name) : b.title);
    keys.push_back(foldCase(titles.back()));
    stems.push_back(foldCase(displayName(b.name)));
  }
  // Among books with the same title, one whose file is not named after it is shown by its file's name.
  std::vector<std::string> named = titles, namedKeys = keys;
  for (size_t i = 0; i < books.size(); ++i) {   // (a book without a title is named after its file already)
    bool shared = false;
    for (size_t j = 0; j < books.size() && !shared; ++j) shared = j != i && keys[j] == keys[i];
    const std::string file = nameKey(displayName(books[i].name), false);
    if (!shared || file == nameKey(titles[i], true) || file == nameKey(titles[i], false)) continue;
    const std::string pretty = fileTitle(books[i].name);
    if (pretty.find_first_not_of(' ') == std::string::npos) continue;   // "-.txt": no name; the brackets below
    named[i] = pretty;
    namedKeys[i] = foldCase(named[i]);
  }
  // Books that still have the same name say their file names.
  std::vector<std::string> out;
  for (size_t i = 0; i < books.size(); ++i) {
    bool shared = false, sameStem = false;
    for (size_t j = 0; j < books.size(); ++j) {
      if (j == i || namedKeys[j] != namedKeys[i]) continue;
      shared = true;
      sameStem = sameStem || stems[j] == stems[i];
    }
    if (!shared) out.push_back(named[i]);
    else if (books[i].title.empty()) out.push_back(displayName(books[i].name, true));
    else {
      std::string file = displayName(books[i].name, sameStem);
      if (file.find_first_not_of(' ') == std::string::npos) file = books[i].name;   // "_.txt" says itself
      out.push_back(titles[i] + " (" + file + ")");
    }
  }
  return out;
}

ShelfBook* Shelf::find(const std::string& name) {
  for (ShelfBook& b : books_)
    if (b.name == name) return &b;
  return nullptr;
}

void Shelf::setTextSize(int size) {
  if (size < 0) size = 0;
  if (size >= kSizes) size = kSizes - 1;
  if (size != size_) {
    dirty_ = true;
    sizeChosen_ = true;
  }
  size_ = size;
}

void Shelf::touch(ShelfBook& book) {
  if (absentSeen_ && std::find(moved_.begin(), moved_.end(), book.name) == moved_.end()) moved_.push_back(book.name);
  book.lastRead = ++counter_;
  dirty_ = true;
  sort();
}

bool Shelf::load(std::vector<ShelfBook>& saved) {
  std::string text;
  if (!folder_.read(kStateFile, 0, text, kMaxStateFile)) return false;
  size_t start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(start, end - start);
    start = end + 1;
    if (line.compare(0, 5, "size ") == 0) {
      uint64_t n;
      if (number(line.substr(5), n) && n < (uint64_t)kSizes) size_ = (int)n;
      continue;
    }
    const std::vector<std::string> f = split(line, '\t');
    if (f.size() != 8 || f[0] != "book") continue;
    ShelfBook b;
    uint64_t bytes, chapter, offset, perMille, lastRead;
    if (!number(f[2], bytes) || !number(f[3], chapter) || !number(f[4], offset) || !number(f[5], perMille) ||
        !number(f[6], lastRead) || chapter > 0xFFFFFFu || offset > 0xFFFFFFFFu || perMille > 1000 ||
        lastRead > 0xFFFFFFFFu)
      continue;
    b.name = f[1];
    b.bytes = (int64_t)bytes;
    b.chapter = (uint32_t)chapter;
    b.offset = (uint32_t)offset;
    b.perMille = (uint16_t)perMille;
    b.lastRead = (uint32_t)lastRead;
    b.title = f[7];
    b.titleKnown = true;
    counter_ = std::max(counter_, b.lastRead);
    saved.push_back(std::move(b));
  }
  return true;
}

// Whether `a` is further into the book than `b`.
static bool further(const ShelfBook& a, const ShelfBook& b) {
  return a.chapter != b.chapter ? a.chapter > b.chapter : a.offset > b.offset;
}

void Shelf::remember() {
  for (ShelfBook& b : books_) {
    for (size_t i = 0; i < deeper_.size(); ++i) {
      if (deeper_[i].name != b.name) continue;
      if (further(b, deeper_[i])) {
        deeper_.erase(deeper_.begin() + (long)i);
      } else {
        b.chapter = deeper_[i].chapter;
        b.offset = deeper_[i].offset;
        b.perMille = deeper_[i].perMille;
      }
      break;
    }
  }
  for (const ShelfBook& b : books_) {
    bool found = false;
    for (ShelfBook& k : known_) {
      if (k.name != b.name) continue;
      k = b;
      found = true;
      break;
    }
    if (!found) known_.push_back(b);
  }
}

void Shelf::scan() {
  std::vector<Folder::Entry> entries;
  if (!folder_.list(entries)) return;   // no answer (or no folder yet): the shelf stays as it is
  if (loaded_) remember();
  deeper_.clear();   // a new visit: what the child reads now is the place
  if (!loaded_) {
    bool listed = false;
    for (const Folder::Entry& e : entries) listed = listed || e.name == kStateFile;
    // A listing may be short: the card is asked for the file itself, its size and then its text, before it counts
    // as missing.
    std::vector<ShelfBook> saved;
    bool read = false;
    const bool there = listed || folder_.size(kStateFile) >= 0 || (read = load(saved));
    for (int attempt = 0; there && attempt < 3 && !read; ++attempt) {
      saved.clear();
      size_ = kDefaultSize;
      counter_ = 0;
      read = load(saved);
    }
    loaded_ = read || !there;   // no file yet: nothing to lose
    absentSeen_ = !there;
    moved_.clear();
    sizeChosen_ = false;
    if (loaded_) {
      // The file's places, and those of books read in this run that it does not have yet.
      for (ShelfBook& k : known_) {
        bool inFile = false;
        for (const ShelfBook& s : saved) inFile = inFile || s.name == k.name;
        if (!inFile) saved.push_back(std::move(k));
      }
      known_ = std::move(saved);
      unreadableVisits_ = 0;
    } else {
      size_ = kDefaultSize;
      ++unreadableVisits_;
      if (unreadableVisits_ == 1) services_.log("Reader: the file of the places (books/reader.pos) cannot be read");
      if (unreadableVisits_ >= kUnreadableVisits) {
        // It never could be read: what the shelf holds from now on is written over it at the next save.
        services_.log("Reader: the file of the places could not be read at three visits and is written anew");
        loaded_ = true;
        dirty_ = true;
      }
      remember();   // the places of this visit, if any
    }
  }
  const std::vector<ShelfBook>& saved = known_;
  books_.clear();
  for (const Folder::Entry& e : entries) {
    const bool epub = isEpubName(e.name);
    if (!epub && !isTextName(e.name)) continue;
    if (books_.size() >= kMaxBooks) break;
    ShelfBook b;
    b.name = e.name;
    b.bytes = e.size;
    b.epub = epub;
    for (const ShelfBook& s : saved) {
      if (s.name != e.name || s.bytes != e.size) continue;
      b.title = s.title;
      b.titleKnown = s.titleKnown;
      b.chapter = s.chapter;
      b.offset = s.offset;
      b.perMille = s.perMille;
      b.lastRead = s.lastRead;
    }
    books_.push_back(std::move(b));
  }
  for (ShelfBook& k : known_) {
    bool listed = false;
    for (const Folder::Entry& e : entries) listed = listed || e.name == k.name;
    k.missed = listed ? 0 : (uint8_t)std::min(k.missed + 1, 255);
  }
  sort();
}

// The state file turned up after the scan found none: its records become the shelf's. The books opened in this
// visit come first, as read last, and keep this visit's place where it is further than the file's; where it is not
// (the book was opened at its start, its place unknown), the file's place stays until this visit reads past it.
void Shelf::adopt(std::vector<ShelfBook>& saved) {
  auto moved = [&](const std::string& name) { return std::find(moved_.begin(), moved_.end(), name) != moved_.end(); };
  std::vector<ShelfBook> merged;
  for (ShelfBook& s : saved) {
    if (!moved(s.name)) {
      merged.push_back(std::move(s));
      continue;
    }
    for (ShelfBook& k : known_) {
      if (k.name != s.name || k.bytes != s.bytes || !further(s, k)) continue;
      k.chapter = s.chapter;
      k.offset = s.offset;
      k.perMille = s.perMille;
      deeper_.push_back(s);
    }
  }
  std::vector<ShelfBook*> own;
  for (ShelfBook& k : known_) {
    bool inFile = false;
    for (const ShelfBook& m : merged) inFile = inFile || m.name == k.name;
    if (!inFile) merged.push_back(k);
  }
  known_ = std::move(merged);
  // The ones opened in this visit, in the order they were opened, after every place in the file.
  for (ShelfBook& k : known_)
    if (moved(k.name)) own.push_back(&k);
  std::sort(own.begin(), own.end(), [](const ShelfBook* a, const ShelfBook* b) { return a->lastRead < b->lastRead; });
  for (ShelfBook* k : own) k->lastRead = ++counter_;
  // What the shelf shows, from those records.
  for (ShelfBook& b : books_) {
    for (const ShelfBook& k : known_) {
      if (k.name != b.name || k.bytes != b.bytes) continue;
      b.title = k.title;
      b.titleKnown = k.titleKnown || b.titleKnown;
      b.chapter = k.chapter;
      b.offset = k.offset;
      b.perMille = k.perMille;
      b.lastRead = k.lastRead;
    }
  }
  moved_.clear();
  sort();
}

void Shelf::sort() {
  std::stable_sort(books_.begin(), books_.end(), [](const ShelfBook& a, const ShelfBook& b) {
    if (a.lastRead != b.lastRead) return a.lastRead > b.lastRead;
    const std::string ka = sortKey(a.title.empty() ? displayName(a.name) : a.title);
    const std::string kb = sortKey(b.title.empty() ? displayName(b.name) : b.title);
    return ka != kb ? ka < kb : a.name < b.name;
  });
}

bool Shelf::save() {
  if (!dirty_) return true;
  remember();                   // kept in memory, to be written once the file can be
  if (!loaded_) return false;   // the card has a state file that could not be read: it is not written over
  if (absentSeen_) {
    // The scan found no state file. The card is asked once more before anything is written: if it has one after
    // all, its places come first, and this visit's go with them for the books it does not have.
    std::vector<ShelfBook> saved;
    const bool there = folder_.size(kStateFile) >= 0;
    const int chosen = size_;
    if (load(saved)) {
      if (sizeChosen_) size_ = chosen;
      adopt(saved);
      absentSeen_ = false;   // taken: a write refused now is tried again with these records, not asked for anew
    } else if (there) {
      loaded_ = false;   // there, and not readable: the next scan reads it, or heals it (scan())
      absentSeen_ = false;
      return false;
    }
  }
  std::string text = "reader 1\nsize " + std::to_string(size_) + "\n";
  std::vector<ShelfBook> kept;
  for (ShelfBook& b : known_) {
    if (!b.titleKnown && b.lastRead == 0) continue;
    if (kept.size() >= kMaxBooks) break;
    // A book the listings did not show is kept while the card still has it under its name and size, and until
    // kMissedListings listings in a row left it out.
    if (!find(b.name) && b.missed >= kMissedListings && folder_.size(b.name) != b.bytes) continue;
    kept.push_back(std::move(b));
  }
  known_ = std::move(kept);
  for (const ShelfBook& b : known_) {
    text += "book\t" + b.name + "\t" + std::to_string(b.bytes) + "\t" + std::to_string(b.chapter) + "\t" +
            std::to_string(b.offset) + "\t" + std::to_string(b.perMille) + "\t" + std::to_string(b.lastRead) + "\t" +
            clean(b.title) + "\n";
  }
  if (!folder_.write(kStateFile, text)) return false;
  absentSeen_ = false;
  dirty_ = false;
  return true;
}

}  // namespace reader
}  // namespace apps
