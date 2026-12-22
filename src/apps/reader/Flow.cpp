#include "apps/reader/Flow.h"

#include <algorithm>
#include <vector>

#include "apps/reader/Xml.h"
#include "ui/Text.h"

namespace apps {
namespace reader {
namespace flow {

namespace {

}  // namespace

// Builds a flow paragraph by paragraph and keeps its rules: no space at a line's ends, no runs of spaces, at most
// one empty paragraph in a row, none at the start and none at the end. The finished paragraphs may be taken out
// while it writes (an empty paragraph is written only with the paragraph after it).
class Writer {
public:
  // A paragraph this long is ended at its next space, and one twice as long anywhere: a chapter that is one
  // paragraph (a converter that wrote no <p>) still comes in parts that fit the memory.
  static constexpr size_t kLongParagraph = 64 * 1024;

  // The flow is no longer than its source without the markup: room for that much once, not a string that doubles.
  void reserve(size_t bytes) { out_.reserve(bytes); }
  void character(uint32_t cp) {
    switch (cp) {
      case ' ': case '\t': case '\r': case '\n': case 0x2002: case 0x2003: case 0x2004: case 0x2005: case 0x2006:
      case 0x2007: case 0x2008: case 0x2009: case 0x200A: case 0x3000:
        if (!line_.empty() && line_.back() != kLineBreak) space_ = true;
        return;
      case 0x200B: case 0x200C: case 0x200D: case 0x2060: case 0xFEFF:   // invisible: only in the way
        return;
      case 0x2028: lineBreak(); return;
      case 0x2029: endParagraph(); return;
      default: break;
    }
    if (cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0)) return;
    if (line_.size() >= 2 * kLongParagraph || (space_ && line_.size() >= kLongParagraph)) endParagraph();
    // Look-alikes the fonts have, for characters they lack.
    switch (cp) {
      case 0x2010: case 0x2011: case 0x2012: case 0x2212: cp = '-'; break;
      case 0x2015: cp = 0x2014; break;
      case 0x201B: cp = 0x2018; break;
      case 0x201F: cp = 0x201C; break;
      case 0x2032: cp = '\''; break;
      case 0x2033: cp = '"'; break;
      case 0x2022: case 0x2023: case 0x25E6: case 0x2043: cp = 0xB7; break;
      case 0x202F: cp = 0xA0; break;
      default: break;
    }
    if (space_) {
      line_ += ' ';
      space_ = false;
    }
    xml::appendUtf8(line_, cp);
  }

  void text(std::string_view utf8) {
    for (size_t pos = 0; pos < utf8.size();) character(ui::text::decode(utf8, pos));
  }

  void lineBreak() {
    space_ = false;
    if (line_.empty()) return;
    // Two breaks in a row are a blank line inside the paragraph; more add nothing.
    if (line_.size() >= 2 && line_[line_.size() - 1] == kLineBreak && line_[line_.size() - 2] == kLineBreak) return;
    line_ += kLineBreak;
  }

  void heading(bool on) {
    endParagraph();
    heading_ = on;
  }

  void endParagraph() {
    space_ = false;
    while (!line_.empty() && (line_.back() == kLineBreak || line_.back() == ' ')) line_.pop_back();
    if (line_.empty()) return;
    if (onlySpaces(line_)) {   // <p>&nbsp;</p>: a spacer
      line_.clear();
      blank();
      return;
    }
    if (blankBefore_) out_ += '\n';
    blankBefore_ = false;
    if (heading_) out_ += kHeading;
    out_ += line_;
    out_ += '\n';
    line_.clear();
    wrote_ = true;
  }

  void blank() {
    endParagraph();
    if (wrote_) blankBefore_ = true;
  }

  std::string finish() {
    endParagraph();
    blankBefore_ = false;   // no trailing blank
    return std::move(out_);
  }

  // The paragraphs written so far, to be taken out.
  std::string& out() { return out_; }

private:
  static bool onlySpaces(const std::string& s) {
    for (size_t pos = 0; pos < s.size();) {
      const uint32_t cp = ui::text::decode(s, pos);
      if (cp != ' ' && cp != 0xA0 && cp != kLineBreak) return false;
    }
    return true;
  }

  std::string out_;
  std::string line_;
  bool space_ = false;
  bool heading_ = false;
  bool wrote_ = false;         // a paragraph was written
  bool blankBefore_ = false;   // an empty paragraph comes before the next one
};

namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

bool oneOf(const xml::Tag& t, std::initializer_list<const char*> names) {
  for (const char* n : names)
    if (xml::is(t, n)) return true;
  return false;
}

bool headingTag(const xml::Tag& t) {
  return t.name.size() == 2 && lower(t.name[0]) == 'h' && t.name[1] >= '1' && t.name[1] <= '6';
}

// Windows-1252's 0x80..0x9F; 0 where it has none.
constexpr uint16_t kWindows1252[32] = {0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                       0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
                                       0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                       0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

}  // namespace

XhtmlFlow::XhtmlFlow() : w_(new Writer) {}
XhtmlFlow::~XhtmlFlow() = default;
XhtmlFlow::XhtmlFlow(const XhtmlFlow& other) : w_(new Writer) { *this = other; }
XhtmlFlow& XhtmlFlow::operator=(const XhtmlFlow& other) {
  if (this == &other) return *this;
  *w_ = *other.w_;
  pending_ = other.pending_;
  dropping_ = other.dropping_;
  drop_ = other.drop_;
  dropName_ = other.dropName_;
  skip_ = other.skip_;
  pre_ = other.pre_;
  taken_ = other.taken_;
  return *this;
}

void XhtmlFlow::reserve(size_t bytes) { w_->reserve(bytes); }

void XhtmlFlow::feed(std::string_view bytes) {
  pending_.append(bytes.data(), bytes.size());
  process(false);
}

std::string XhtmlFlow::finish() {
  process(true);
  std::string out = w_->finish();
  taken_ += out.size();
  return out;
}

void XhtmlFlow::take(std::string& to) {
  std::string& out = w_->out();
  taken_ += out.size();
  to.append(out);
  out.clear();
}

uint64_t XhtmlFlow::written() const { return taken_ + w_->out().size(); }

// Takes the complete pieces of `pending_` (text up to a tag, whole tags, comments and sections), and at the end of
// the document all of it. Text without a tag after it is taken but for its last bytes, which may be the start of a
// character or an entity: so the flow is the same however the document is cut into pieces.
void XhtmlFlow::process(bool final) {
  Writer& w = *w_;
  const std::string_view x = pending_;
  size_t pos = 0;
  if (dropping_) {
    while (pos < x.size() && !drop_.step(x[pos])) ++pos;
    if (pos == x.size()) {
      pending_.clear();
      return;
    }
    ++pos;
    dropping_ = false;
    applyLong(drop_);
  }
  while (pos < x.size()) {
    if (x[pos] != '<') {
      size_t stop = x.find('<', pos);
      if (stop == std::string_view::npos) {
        if (!final && x.size() - pos <= kHold) break;
        stop = final ? x.size() : x.size() - kHold;
      }
      size_t i = pos;
      if (skip_) {
        i = stop;
      } else {
        // Characters and entities go to the writer one by one, spaces too: it joins white space across tags
        // ("a <b>b</b> c"). In preformatted text the line ends are the author's.
        while (i < stop) {
          if (pre_ && x[i] == '\n') {
            w.lineBreak();
            ++i;
          } else if (x[i] == '&') {
            size_t at = i;
            const uint32_t cp = xml::entity(x, at);
            if (cp) {
              w.character(cp);
              i = at;
            } else {
              w.character('&');
              ++i;
            }
          } else {
            w.character(ui::text::decode(x, i));
          }
        }
      }
      pos = i;
      continue;
    }
    // A tag, a comment or a section: only when it is whole, and left out when it is longer than kMaxTag.
    if (x.size() - pos >= 9) {
      TagEnd e;
      size_t q = pos + e.begin(x.substr(pos));
      while (q < x.size() && !e.step(x[q])) ++q;
      const size_t limit = pos + kMaxTag;
      const bool whole = q < x.size();
      if (whole ? q + 1 > limit : x.size() > limit) {
        // Too long: its opening is kept for what the tag does, the rest is passed over.
        dropName_.clear();
        if (e.kind == TagEnd::Kind::Tag) {
          size_t n = pos + 1;
          if (n < x.size() && x[n] == '/') ++n;
          auto ends = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '/' || c == '>'; };
          while (n < x.size() && n - pos <= kMaxName && !ends(x[n])) ++n;
          if (n - pos <= kMaxName) dropName_.assign(x.substr(pos, n - pos));
        }
        if (whole) {
          pos = q + 1;
          applyLong(e);
          continue;
        }
        dropping_ = true;
        drop_ = e;
        pos = x.size();
        break;
      } else if (!whole && !final) {
        break;
      }
    } else if (!final) {
      break;   // too short to tell a comment or a section from a tag
    }
    xml::Tag t;
    std::string_view cdata;
    if (!xml::scan(x, pos, t, &cdata)) {
      if (!skip_ && !cdata.empty()) w.text(cdata);
      continue;
    }
    apply(t);
  }
  pending_.erase(0, pos);
}

void XhtmlFlow::applyLong(const TagEnd& end) {
  if (dropName_.empty()) return;
  const std::string tag = dropName_ + (end.slash ? "/>" : ">");
  dropName_.clear();
  size_t at = 0;
  xml::Tag t;
  if (xml::scan(tag, at, t)) apply(t);
}

void XhtmlFlow::apply(const xml::Tag& t) {
  Writer& w = *w_;
  {
    if (oneOf(t, {"head", "script", "style", "svg", "math", "object"})) {
      if (t.selfClosing) return;
      if (t.closing) {
        if (skip_) --skip_;
      } else {
        ++skip_;
      }
      return;
    }
    if (skip_) return;
    if (headingTag(t)) {
      w.heading(!t.closing && !t.selfClosing);
    } else if (xml::is(t, "br")) {
      w.lineBreak();
    } else if (xml::is(t, "hr")) {
      w.blank();
    } else if (xml::is(t, "pre")) {
      w.endParagraph();
      if (t.closing) {
        if (pre_) --pre_;
      } else if (!t.selfClosing) {
        ++pre_;
      }
    } else if (xml::is(t, "li")) {
      w.endParagraph();
      if (!t.closing) w.text("\u2013 ");   // the en dash: a bullet the fonts have
    } else if (oneOf(t, {"td", "th"})) {
      w.character(' ');
    } else if (oneOf(t, {"p", "div", "ul", "ol", "dl", "dt", "dd", "blockquote", "section", "article", "header",
                         "footer", "nav", "aside", "figure", "figcaption", "table", "tr", "caption", "body",
                         "address", "center", "main", "tbody", "thead", "tfoot"})) {
      w.endParagraph();
    }
  }
}

// The ends xml::scan() finds: "-->" after "<!--", "]]>" after "<![CDATA[", the first '>' after "<?" and "<!", and
// the first '>' outside quotes after any other '<'.
size_t XhtmlFlow::TagEnd::begin(std::string_view rest) {
  *this = TagEnd();
  if (rest.substr(0, 4) == "<!--") {
    kind = Kind::Comment;
    return 4;
  }
  if (rest.substr(0, 9) == "<![CDATA[") {
    kind = Kind::Section;
    return 9;
  }
  if (rest[1] == '?' || rest[1] == '!') kind = Kind::Other;
  return 1;
}

bool XhtmlFlow::TagEnd::step(char c) {
  switch (kind) {
    case Kind::Comment:
    case Kind::Section: {
      const char mark = kind == Kind::Comment ? '-' : ']';
      if (c == '>' && run >= 2) return true;
      run = c == mark ? (uint8_t)(run < 2 ? run + 1 : 2) : 0;
      return false;
    }
    case Kind::Other:
      return c == '>';
    case Kind::Tag:
      if (quote) {
        if (c == quote) quote = 0;
        slash = false;   // a value's '/' is no "/>"
      } else if (c == '"' || c == '\'') {
        quote = c;
      } else if (c == '>') {
        return true;
      } else {
        slash = c == '/';
      }
      return false;
  }
  return false;
}

std::string fromXhtml(std::string_view x) {
  XhtmlFlow f;
  f.reserve(x.size());
  f.feed(x);
  return f.finish();
}

bool validUtf8(std::string_view text, bool sampleMayEndInside) {
  for (size_t pos = 0; pos < text.size();) {
    const size_t at = pos;
    const uint32_t cp = ui::text::decode(text, pos);
    if (cp != ui::text::kReplacementChar) continue;
    // A real U+FFFD in the text is three bytes EF BF BD and is valid.
    if (pos - at == 3 && (uint8_t)text[at] == 0xEF && (uint8_t)text[at + 1] == 0xBF && (uint8_t)text[at + 2] == 0xBD)
      continue;
    if (sampleMayEndInside && pos == text.size() && text.size() - at < 4) return true;
    return false;
  }
  return true;
}

std::string utf8FromUtf16(std::string_view bytes, bool bigEndian) {
  std::string out;
  out.reserve(bytes.size() + bytes.size() / 2);
  auto unit = [&](size_t at) -> uint32_t {
    const uint8_t a = (uint8_t)bytes[at], b = (uint8_t)bytes[at + 1];
    return bigEndian ? (uint32_t)(a << 8 | b) : (uint32_t)(b << 8 | a);
  };
  size_t at = 0;
  if (bytes.size() >= 2 && unit(0) == 0xFEFF) at = 2;
  while (at + 1 < bytes.size()) {
    uint32_t cp = unit(at);
    at += 2;
    if (cp >= 0xD800 && cp <= 0xDBFF && at + 1 < bytes.size() && unit(at) >= 0xDC00 && unit(at) <= 0xDFFF) {
      cp = 0x10000 + ((cp - 0xD800) << 10) + (unit(at) - 0xDC00);
      at += 2;
    } else if (cp >= 0xD800 && cp <= 0xDFFF) {
      cp = ui::text::kReplacementChar;
    }
    xml::appendUtf8(out, cp);
  }
  return out;
}

namespace {

TextStyle::Utf16 utf16Of(std::string_view sample) {
  if (sample.size() >= 2 && (uint8_t)sample[0] == 0xFF && (uint8_t)sample[1] == 0xFE) return TextStyle::Utf16::LittleEndian;
  if (sample.size() >= 2 && (uint8_t)sample[0] == 0xFE && (uint8_t)sample[1] == 0xFF) return TextStyle::Utf16::BigEndian;
  return TextStyle::Utf16::No;
}

}  // namespace

TextStyle textStyleOf(std::string_view raw) {
  TextStyle style;
  style.utf16 = utf16Of(raw);
  std::string decoded;
  if (style.utf16 != TextStyle::Utf16::No) decoded = utf8FromUtf16(raw, style.utf16 == TextStyle::Utf16::BigEndian);
  const std::string_view sample = style.utf16 != TextStyle::Utf16::No ? std::string_view(decoded) : raw;
  style.windows1252 = !validUtf8(sample, true);
  // A text broken at a fixed width (as Project Gutenberg's are): most lines nearly as long as the longest ones,
  // between 50 and 120 characters, the paragraphs apart by blank lines and of several lines each. Verse is
  // shorter or uneven; a file with a line per paragraph has longer lines, mostly one between two blank lines.
  // Lengths are in characters: a Czech line of 78 has about 90 bytes.
  std::vector<size_t> lengths;
  int blank = 0, groups = 0;
  bool inGroup = false;
  size_t start = 0;
  while (start < sample.size()) {
    size_t end = sample.find('\n', start);
    if (end == std::string_view::npos) break;   // the last line may be cut by the sample
    size_t stop = end;
    if (stop > start && sample[stop - 1] == '\r') --stop;
    size_t chars = 0;
    if (style.windows1252) {
      chars = stop - start;
    } else {
      for (size_t i = start; i < stop; ++i) chars += ((uint8_t)sample[i] & 0xC0) != 0x80;
    }
    if (chars == 0) {
      ++blank;
      inGroup = false;
    } else {
      lengths.push_back(chars);
      if (!inGroup) ++groups;
      inGroup = true;
    }
    start = end + 1;
  }
  const int lines = (int)lengths.size();
  int longer = 0;
  for (size_t len : lengths) longer += len > 82;
  // The width the text was broken at: the length that a tenth of the lines reach.
  size_t width = 0;
  if (lines) {
    std::vector<size_t> sorted = lengths;
    std::sort(sorted.begin(), sorted.end());
    width = sorted[(sorted.size() * 9) / 10];
  }
  int filled = 0;
  for (size_t len : lengths) filled += len * 4 >= width * 3 && len <= width + width / 10;
  const bool severalLines = groups > 0 && lines >= 2 * groups;   // a paragraph has two lines or more on average
  style.unwrap = lines >= 20 && blank > 0 && severalLines && width >= 50 && width <= 120 && filled * 10 >= lines * 6;
  // Longer than a line that was broken at a fixed width, and so longer than a line on the page at every size; but
  // not where blank lines part paragraphs of several lines.
  style.lineIsParagraph = !style.unwrap && longer * 2 > lines && !(blank > 0 && severalLines);
  return style;
}

std::string fromText(std::string_view raw, const TextStyle& style) {
  std::string decoded;
  if (style.utf16 != TextStyle::Utf16::No) decoded = utf8FromUtf16(raw, style.utf16 == TextStyle::Utf16::BigEndian);
  const std::string_view text = style.utf16 != TextStyle::Utf16::No ? std::string_view(decoded) : raw;
  Writer w;
  int blankLines = 0;
  bool lineHasText = false;
  for (size_t pos = 0; pos < text.size();) {
    uint32_t cp;
    if (style.windows1252) {
      const uint8_t b = (uint8_t)text[pos++];
      cp = b >= 0x80 && b < 0xA0 ? kWindows1252[b - 0x80] : b;
      if (cp == 0) continue;
    } else {
      cp = ui::text::decode(text, pos);
    }
    if (cp == '\r') continue;
    if (cp == '\n') {
      if (!lineHasText) {
        ++blankLines;
      } else if (style.unwrap) {
        w.character(' ');
      } else if (style.lineIsParagraph) {
        w.endParagraph();
      } else {
        w.lineBreak();
      }
      lineHasText = false;
      continue;
    }
    if (cp == ' ' || cp == '\t') {   // a line of spaces only is a blank line
      w.character(cp);
      continue;
    }
    if (!lineHasText && blankLines) {
      w.endParagraph();
      if (blankLines >= 2) w.blank();
      blankLines = 0;
    }
    lineHasText = true;
    w.character(cp);
  }
  return w.finish();
}

}  // namespace flow
}  // namespace reader
}  // namespace apps
