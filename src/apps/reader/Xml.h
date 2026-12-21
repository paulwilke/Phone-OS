#pragma once

// A forgiving scanner for the XML of an EPUB (D-82): the container, the package, the table of contents and the
// XHTML of the chapters. It does not build a tree and does not validate; it walks tags and text in order, which is
// all a reader needs and what keeps a malformed book readable.
//
// Adapted from the XML scanning of Draftling's EPUB reader (firmware/components/editor/epub.cpp of
// https://github.com/clackups/draftling, MIT, Copyright (c) 2025 clackups), which Inkdeck uses for its reader;
// rewritten over std::string_view. The notice is in THIRD_PARTY.md.

#include <cstdint>
#include <string>
#include <string_view>

namespace apps {
namespace reader {
namespace xml {

struct Tag {
  std::string_view name;    // the local name, any prefix ("dc:", "opf:") dropped
  std::string_view attrs;   // everything between the name and the closing '>'
  bool closing = false;     // </name>
  bool selfClosing = false; // <name/>
};

// At text[pos] == '<': reads a tag, a comment, a CDATA section, a processing instruction or a doctype, and moves
// `pos` behind it. True when it was a tag (filled into `tag`). A CDATA section's text goes to `cdata`.
bool scan(std::string_view text, size_t& pos, Tag& tag, std::string_view* cdata = nullptr);

// The tag's name, compared without regard to ASCII case.
bool is(const Tag& tag, std::string_view name);

// The value of an attribute ("epub:type" matches the attribute with that prefix), entities decoded; empty when
// the tag has none.
std::string attr(const Tag& tag, std::string_view name);

// At text[pos] == '&': the code point of a character reference or a known entity, and `pos` moved behind it;
// 0 (and `pos` unchanged) when it is none, so the '&' is taken literally.
uint32_t entity(std::string_view text, size_t& pos);

// Appends one code point as UTF-8.
void appendUtf8(std::string& out, uint32_t codePoint);

// The text up to the next '<' from `pos` on, entities decoded, appended to `out`; `pos` moves to the '<'. Runs of
// white space become one space, also across calls (a space is not added after one that ends `out`).
void appendText(std::string_view text, size_t& pos, std::string& out);

// `s` without leading and trailing spaces.
std::string trimmed(const std::string& s);

// An archive path from an href inside the file at `base` ("OEBPS/text/ch1.xhtml"): percent escapes decoded,
// a fragment or query dropped, "." and ".." resolved.
std::string resolve(std::string_view base, std::string_view href);

}  // namespace xml
}  // namespace reader
}  // namespace apps
