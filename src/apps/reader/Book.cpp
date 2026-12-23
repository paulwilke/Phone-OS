#include "apps/reader/Book.h"

namespace apps {
namespace reader {

namespace {

bool endsWithIgnoringCase(const std::string& s, const char* suffix) {
  const std::string_view x(suffix);
  if (s.size() <= x.size()) return false;
  for (size_t i = 0; i < x.size(); ++i) {
    char c = s[s.size() - x.size() + i];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c != x[i]) return false;
  }
  return true;
}

BookError fromEpub(Epub::Error e) {
  switch (e) {
    case Epub::Error::None: return BookError::None;
    case Epub::Error::Unreadable: return BookError::Unreadable;
    case Epub::Error::Protected: return BookError::Protected;
    case Epub::Error::NoChapters: return BookError::Empty;
    case Epub::Error::TooLarge: return BookError::TooLarge;
    case Epub::Error::NotEpub: case Epub::Error::Broken: break;
  }
  return BookError::NotEpub;
}

constexpr size_t kTitleMax = 60;
constexpr size_t kWindow = 4096;   // how far after a part's nominal start its line end is looked for

}  // namespace

bool isEpubName(const std::string& name) { return endsWithIgnoringCase(name, ".epub"); }
bool isTextName(const std::string& name) { return endsWithIgnoringCase(name, ".txt"); }

int64_t FolderSource::size() {
  if (size_ == -2) size_ = folder_.size(name_);
  return size_;
}

bool FolderSource::read(uint64_t offset, size_t n, std::string& out) {
  out.clear();
  if (n == 0) return true;
  // The card is read in pieces: a chapter of a few hundred kilobytes is not asked for in one call.
  constexpr size_t kPiece = 32 * 1024;
  std::string piece;
  out.reserve(n);
  while (out.size() < n) {
    const size_t want = n - out.size() < kPiece ? n - out.size() : kPiece;
    if (!folder_.read(name_, offset + out.size(), piece, want) || piece.empty()) return false;
    out += piece;
  }
  if (out.size() > n) out.resize(n);
  return true;
}

BookError EpubBook::open() {
  sections_.clear();
  const BookError e = fromEpub(epub_.open(source_));
  if (e != BookError::None) return e;
  for (size_t c = 0; c < epub_.chapters().size(); ++c)
    for (size_t p = 0; p < epub_.parts(c); ++p) sections_.push_back({c, p});
  return BookError::None;
}

uint64_t EpubBook::weight(size_t chapter) const {
  if (chapter >= sections_.size()) return 0;
  const Section& s = sections_[chapter];
  // At least one: an empty title page still counts as a step through the book.
  return epub_.partStart(s.chapter, s.part + 1) - epub_.partStart(s.chapter, s.part) + 1;
}

std::string EpubBook::chapterTitle(size_t chapter) const {
  return chapter < sections_.size() ? epub_.chapters()[sections_[chapter].chapter].title : std::string();
}

bool EpubBook::prepare(size_t chapter, uint64_t& budget) {
  if (chapter >= sections_.size()) return true;
  uint64_t spent = 0;
  const bool ready = epub_.prepare(sections_[chapter].chapter, sections_[chapter].part, budget, &spent);
  budget = spent >= budget ? 0 : budget - spent;
  return ready;
}

BookError EpubBook::chapter(size_t index, std::string& flow) {
  flow.clear();
  if (index >= chapterCount()) return BookError::Empty;
  return fromEpub(epub_.part(sections_[index].chapter, sections_[index].part, flow));
}

BookError TextBook::open() {
  const int64_t size = source_.size();
  if (size < 0) return BookError::Unreadable;
  if (size == 0) return BookError::Empty;
  size_ = (uint64_t)size;
  parts_ = (size_t)((size_ + kTextPart - 1) / kTextPart);
  std::string sample;
  if (!source_.read(0, size_ < kSample ? (size_t)size_ : kSample, sample)) return BookError::Unreadable;
  style_ = flow::textStyleOf(sample);
  // A short first line is the title (the poem's name over the poem); a long one is already the text.
  flow::TextStyle firstStyle = style_;
  if (style_.utf16 != flow::TextStyle::Utf16::No) {
    sample = flow::utf8FromUtf16(sample, style_.utf16 == flow::TextStyle::Utf16::BigEndian);
    firstStyle.utf16 = flow::TextStyle::Utf16::No;
  }
  const std::string first = flow::fromText(sample.substr(0, sample.find('\n')), firstStyle);
  firstLine_ = first.size() <= kTitleMax && first.find(flow::kLineBreak) == std::string::npos ? first : std::string();
  while (!firstLine_.empty() && firstLine_.back() == '\n') firstLine_.pop_back();
  return BookError::None;
}

uint64_t TextBook::weight(size_t chapter) const {
  if (chapter >= parts_) return 0;
  const uint64_t start = chapter * kTextPart;
  return (size_ - start < kTextPart ? size_ - start : kTextPart);
}

bool TextBook::partStart(size_t index, uint64_t& at) {
  if (index == 0) {
    at = 0;
    return true;
  }
  const uint64_t nominal = index * kTextPart;
  if (nominal >= size_) {
    at = size_;
    return true;
  }
  const size_t n = size_ - nominal < kWindow ? (size_t)(size_ - nominal) : kWindow;
  std::string window;
  if (!source_.read(nominal, n, window)) return false;
  if (style_.utf16 != flow::TextStyle::Utf16::No) return utf16PartStart(nominal, window, at);
  // A blank line is the best place, a line end the next best; without either, a character boundary.
  size_t cut = window.find("\n\n");
  if (cut == std::string::npos) cut = window.find("\r\n\r\n");
  if (cut == std::string::npos) cut = window.find('\n');
  if (cut != std::string::npos) {
    at = nominal + cut + 1;
    return true;
  }
  size_t k = 0;
  if (!style_.windows1252)
    while (k < window.size() && ((uint8_t)window[k] & 0xC0) == 0x80) ++k;
  at = nominal + k;
  return true;
}

// The same for UTF-16: a cut between two code units (kTextPart is even, so `nominal` is at one), after a line end
// where there is one, never inside a surrogate pair.
bool TextBook::utf16PartStart(uint64_t nominal, const std::string& window, uint64_t& at) const {
  const bool big = style_.utf16 == flow::TextStyle::Utf16::BigEndian;
  auto unit = [&](size_t k) -> uint32_t {
    const uint8_t a = (uint8_t)window[k], b = (uint8_t)window[k + 1];
    return big ? (uint32_t)(a << 8 | b) : (uint32_t)(b << 8 | a);
  };
  size_t lineEnd = std::string::npos;
  for (size_t k = 0; k + 1 < window.size(); k += 2) {
    if (unit(k) != '\n') continue;
    if (lineEnd == std::string::npos) lineEnd = k;
    // a blank line: this line end follows another, maybe with a carriage return between
    size_t before = k;
    if (before >= 2 && unit(before - 2) == '\r') before -= 2;
    if (before >= 2 && unit(before - 2) == '\n') {
      at = nominal + k + 2;
      return true;
    }
  }
  if (lineEnd != std::string::npos) {
    at = nominal + lineEnd + 2;
    return true;
  }
  size_t k = 0;
  while (k + 1 < window.size() && unit(k) >= 0xDC00 && unit(k) <= 0xDFFF) k += 2;
  at = nominal + k;
  return true;
}

BookError TextBook::chapter(size_t index, std::string& flow) {
  flow.clear();
  if (index >= parts_) return BookError::Empty;
  uint64_t start, end;
  if (!partStart(index, start) || !partStart(index + 1, end)) return BookError::Unreadable;
  if (index + 1 == parts_) end = size_;
  if (end <= start) return BookError::None;   // an empty part: the reader goes on to the next
  std::string bytes;
  if (!source_.read(start, (size_t)(end - start), bytes)) return BookError::Unreadable;
  flow = flow::fromText(bytes, style_);
  return BookError::None;
}

}  // namespace reader
}  // namespace apps
