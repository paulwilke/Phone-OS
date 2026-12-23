#include "apps/reader/Xml.h"

#include <vector>

// Adapted from Draftling's epub.cpp (MIT, Copyright (c) 2025 clackups); see Xml.h and THIRD_PARTY.md.

namespace apps {
namespace reader {
namespace xml {

namespace {

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

bool sameIgnoringCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (lower(a[i]) != lower(b[i])) return false;
  return true;
}

struct Named {
  const char* name;
  uint32_t codePoint;
};

// XML's five, and the HTML entities books written for EPUB 2 still use.
constexpr Named kEntities[] = {
    {"amp", '&'},       {"lt", '<'},        {"gt", '>'},         {"quot", '"'},       {"apos", '\''},
    {"nbsp", 0xA0},     {"shy", 0xAD},      {"copy", 0xA9},      {"reg", 0xAE},       {"trade", 0x2122},
    {"mdash", 0x2014},  {"ndash", 0x2013},  {"hellip", 0x2026},  {"lsquo", 0x2018},   {"rsquo", 0x2019},
    {"ldquo", 0x201C},  {"rdquo", 0x201D},  {"sbquo", 0x201A},   {"bdquo", 0x201E},   {"laquo", 0xAB},
    {"raquo", 0xBB},    {"lsaquo", 0x2039}, {"rsaquo", 0x203A},  {"middot", 0xB7},    {"bull", 0x2022},
    {"deg", 0xB0},      {"times", 0xD7},    {"euro", 0x20AC},    {"pound", 0xA3},     {"sect", 0xA7},
    {"para", 0xB6},     {"thinsp", 0x2009}, {"ensp", 0x2002},    {"emsp", 0x2003},    {"zwnj", 0x200C},
    {"zwj", 0x200D},    {"auml", 0xE4},     {"ouml", 0xF6},      {"uuml", 0xFC},      {"Auml", 0xC4},
    {"Ouml", 0xD6},     {"Uuml", 0xDC},     {"szlig", 0xDF},     {"eacute", 0xE9},    {"egrave", 0xE8},
    {"agrave", 0xE0},   {"ccedil", 0xE7},   {"aacute", 0xE1},    {"iacute", 0xED},    {"oacute", 0xF3},
    {"uacute", 0xFA},   {"yacute", 0xFD},   {"ocirc", 0xF4},     {"Aacute", 0xC1},    {"Eacute", 0xC9},
};

}  // namespace

bool scan(std::string_view text, size_t& pos, Tag& tag, std::string_view* cdata) {
  const size_t end = text.size();
  const std::string_view rest = text.substr(pos);
  if (rest.substr(0, 4) == "<!--") {
    const size_t close = text.find("-->", pos + 4);
    pos = close == std::string_view::npos ? end : close + 3;
    return false;
  }
  if (rest.substr(0, 9) == "<![CDATA[") {
    const size_t close = text.find("]]>", pos + 9);
    if (cdata) *cdata = text.substr(pos + 9, (close == std::string_view::npos ? end : close) - (pos + 9));
    pos = close == std::string_view::npos ? end : close + 3;
    return false;
  }
  if (rest.size() >= 2 && (rest[1] == '?' || rest[1] == '!')) {
    const size_t close = text.find('>', pos);
    pos = close == std::string_view::npos ? end : close + 1;
    return false;
  }
  size_t q = pos + 1;
  tag.closing = q < end && text[q] == '/';
  if (tag.closing) ++q;
  const size_t n0 = q;
  while (q < end && !space(text[q]) && text[q] != '/' && text[q] != '>') ++q;
  std::string_view name = text.substr(n0, q - n0);
  const size_t colon = name.find(':');
  if (colon != std::string_view::npos) name = name.substr(colon + 1);
  tag.name = name;
  const size_t a0 = q;
  // The closing '>' outside quoted attribute values.
  char quote = 0;
  for (; q < end; ++q) {
    if (quote) {
      if (text[q] == quote) quote = 0;
    } else if (text[q] == '"' || text[q] == '\'') {
      quote = text[q];
    } else if (text[q] == '>') {
      break;
    }
  }
  tag.attrs = text.substr(a0, q - a0);
  tag.selfClosing = !tag.attrs.empty() && tag.attrs.back() == '/';
  pos = q < end ? q + 1 : end;
  return !tag.name.empty();
}

bool is(const Tag& tag, std::string_view name) { return sameIgnoringCase(tag.name, name); }

std::string attr(const Tag& tag, std::string_view name) {
  const std::string_view a = tag.attrs;
  size_t p = 0;
  while (p < a.size()) {
    while (p < a.size() && (space(a[p]) || a[p] == '/')) ++p;
    const size_t k0 = p;
    while (p < a.size() && !space(a[p]) && a[p] != '=' && a[p] != '/' && a[p] != '>') ++p;
    const std::string_view key = a.substr(k0, p - k0);
    while (p < a.size() && space(a[p])) ++p;
    if (p >= a.size() || a[p] != '=') {
      if (p == k0) ++p;   // a stray character: move on
      continue;
    }
    ++p;
    while (p < a.size() && space(a[p])) ++p;
    if (p >= a.size()) break;
    size_t v0, v1;
    if (a[p] == '"' || a[p] == '\'') {
      const char q = a[p];
      v0 = ++p;
      while (p < a.size() && a[p] != q) ++p;
      v1 = p;
      if (p < a.size()) ++p;
    } else {
      v0 = p;
      while (p < a.size() && !space(a[p]) && a[p] != '>') ++p;
      v1 = p;
    }
    if (sameIgnoringCase(key, name)) {
      std::string value;
      const std::string_view raw = a.substr(v0, v1 - v0);
      for (size_t i = 0; i < raw.size();) {
        if (raw[i] == '&') {
          size_t at = i;
          const uint32_t cp = entity(raw, at);
          if (cp) {
            appendUtf8(value, cp);
            i = at;
            continue;
          }
        }
        value += raw[i++];
      }
      return value;
    }
  }
  return std::string();
}

uint32_t entity(std::string_view text, size_t& pos) {
  const size_t window = text.size() - pos < 12 ? text.size() - pos : 12;
  const size_t semi = text.substr(pos, window).find(';');
  if (semi == std::string_view::npos || semi < 2) return 0;
  const std::string_view body = text.substr(pos + 1, semi - 1);
  uint32_t cp = 0;
  if (body[0] == '#') {
    size_t i = 1;
    uint32_t base = 10;
    if (i < body.size() && (body[i] == 'x' || body[i] == 'X')) {
      base = 16;
      ++i;
    }
    if (i == body.size()) return 0;
    for (; i < body.size(); ++i) {
      const char c = body[i];
      int d = c >= '0' && c <= '9' ? c - '0' : -1;
      if (base == 16 && c >= 'a' && c <= 'f') d = c - 'a' + 10;
      if (base == 16 && c >= 'A' && c <= 'F') d = c - 'A' + 10;
      if (d < 0) return 0;
      cp = cp * base + (uint32_t)d;
      if (cp > 0x10FFFF) return 0;
    }
  } else {
    for (const Named& e : kEntities)
      if (body == e.name) cp = e.codePoint;
  }
  if (cp == 0) return 0;
  pos += semi + 1;
  return cp;
}

void appendUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out += (char)cp;
  } else if (cp < 0x800) {
    out += (char)(0xC0 | cp >> 6);
    out += (char)(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += (char)(0xE0 | cp >> 12);
    out += (char)(0x80 | ((cp >> 6) & 0x3F));
    out += (char)(0x80 | (cp & 0x3F));
  } else {
    out += (char)(0xF0 | cp >> 18);
    out += (char)(0x80 | ((cp >> 12) & 0x3F));
    out += (char)(0x80 | ((cp >> 6) & 0x3F));
    out += (char)(0x80 | (cp & 0x3F));
  }
}

void appendText(std::string_view text, size_t& pos, std::string& out) {
  while (pos < text.size() && text[pos] != '<') {
    const char c = text[pos];
    if (space(c)) {
      if (!out.empty() && out.back() != ' ') out += ' ';
      ++pos;
      continue;
    }
    if (c == '&') {
      const uint32_t cp = entity(text, pos);
      if (cp) {
        appendUtf8(out, cp);
        continue;
      }
    }
    out += c;
    ++pos;
  }
}

std::string trimmed(const std::string& s) {
  const size_t a = s.find_first_not_of(' ');
  if (a == std::string::npos) return std::string();
  return s.substr(a, s.find_last_not_of(' ') - a + 1);
}

std::string resolve(std::string_view base, std::string_view href) {
  std::string h;
  for (size_t i = 0; i < href.size(); ++i) {
    if (href[i] == '#' || href[i] == '?') break;
    if (href[i] == '%' && i + 2 < href.size()) {
      auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
      const int hi = hex(href[i + 1]), lo = hex(href[i + 2]);
      if (hi >= 0 && lo >= 0) {
        h += (char)(hi * 16 + lo);
        i += 2;
        continue;
      }
    }
    h += href[i];
  }
  const size_t slash = base.rfind('/');
  const std::string dir = slash == std::string_view::npos ? std::string() : std::string(base.substr(0, slash + 1));
  const std::string full = !h.empty() && h[0] == '/' ? h.substr(1) : dir + h;
  std::vector<std::string> parts;
  size_t s = 0;
  while (s <= full.size()) {
    size_t e = full.find('/', s);
    if (e == std::string::npos) e = full.size();
    const std::string seg = full.substr(s, e - s);
    if (seg == "..") {
      if (!parts.empty()) parts.pop_back();
    } else if (!seg.empty() && seg != ".") {
      parts.push_back(seg);
    }
    s = e + 1;
  }
  std::string out;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) out += '/';
    out += parts[i];
  }
  return out;
}

}  // namespace xml
}  // namespace reader
}  // namespace apps
