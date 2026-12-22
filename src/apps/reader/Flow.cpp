#include "apps/reader/Flow.h"

#include "apps/reader/Xml.h"
#include "ui/Text.h"

namespace apps {
namespace reader {
namespace flow {

namespace {

// Builds a flow paragraph by paragraph and keeps its rules: no space at a line's ends, no runs of spaces, at most
// one empty paragraph in a row, none at the start.
class Writer {
public:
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
    if (heading_) out_ += kHeading;
    out_ += line_;
    out_ += '\n';
    line_.clear();
  }

  void blank() {
    endParagraph();
    if (out_.empty() || (out_.size() >= 2 && out_[out_.size() - 1] == '\n' && out_[out_.size() - 2] == '\n') ||
        out_ == "\n")
      return;
    out_ += '\n';
  }

  std::string finish() {
    endParagraph();
    while (!out_.empty() && out_.size() >= 2 && out_[out_.size() - 2] == '\n') out_.pop_back();   // no trailing blank
    return std::move(out_);
  }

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
};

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

std::string fromXhtml(std::string_view x) {
  Writer w;
  w.reserve(x.size());
  int skip = 0;   // inside <head>, <script>, <style>, <svg>: nothing of it is text of the book
  int pre = 0;
  size_t pos = 0;
  while (pos < x.size()) {
    if (x[pos] != '<') {
      const size_t start = pos;
      while (pos < x.size() && x[pos] != '<') ++pos;
      if (skip) continue;
      // Characters and entities go to the writer one by one, spaces too: it joins white space across tags
      // ("a <b>b</b> c"). In preformatted text the line ends are the author's.
      for (size_t i = start; i < pos;) {
        if (pre && x[i] == '\n') {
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
      continue;
    }
    xml::Tag t;
    std::string_view cdata;
    if (!xml::scan(x, pos, t, &cdata)) {
      if (!skip && !cdata.empty()) w.text(cdata);
      continue;
    }
    if (oneOf(t, {"head", "script", "style", "svg", "math", "object"})) {
      if (t.selfClosing) continue;
      if (t.closing) {
        if (skip) --skip;
      } else {
        ++skip;
      }
      continue;
    }
    if (skip) continue;
    if (headingTag(t)) {
      w.heading(!t.closing && !t.selfClosing);
    } else if (xml::is(t, "br")) {
      w.lineBreak();
    } else if (xml::is(t, "hr")) {
      w.blank();
    } else if (xml::is(t, "pre")) {
      w.endParagraph();
      if (t.closing) {
        if (pre) --pre;
      } else if (!t.selfClosing) {
        ++pre;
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
  return w.finish();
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
  // A text broken at a fixed width (as Project Gutenberg's are): most lines between 50 and 80 characters, the
  // paragraphs apart by blank lines. Verse is shorter, a file with a line per paragraph has longer lines.
  int lines = 0, filled = 0, blank = 0, longer = 0;
  size_t start = 0;
  while (start < sample.size()) {
    size_t end = sample.find('\n', start);
    if (end == std::string_view::npos) break;   // the last line may be cut by the sample
    size_t len = end - start;
    if (len && sample[end - 1] == '\r') --len;
    if (len == 0) {
      ++blank;
    } else {
      ++lines;
      if (len >= 50 && len <= 82) ++filled;
      if (len > 82) ++longer;
    }
    start = end + 1;
  }
  style.unwrap = lines >= 20 && filled * 10 >= lines * 6 && blank > 0;
  // Longer than a line that was broken at a fixed width, and so longer than a line on the page at every size.
  style.lineIsParagraph = !style.unwrap && longer * 2 > lines;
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
