#pragma once

// The reader's running text (D-83): what a chapter of an EPUB or a part of a text file becomes before it is laid
// out in lines and pages.
//
// A flow is UTF-8 text in paragraphs:
//   '\n'      ends a paragraph. An empty paragraph is a blank line (between stanzas, before a new scene).
//   '\x01'    at the start of a paragraph marks it as a heading.
//   '\v'      a line break inside a paragraph (<br>, a verse of a poem, a single line end of a text file).
//   U+00AD    the soft hyphen stays: the layout may break a word there.
// There are no other control characters, no tabs, no runs of spaces and no space at either end of a line.
// Pictures, tables, styles and links are dropped: the screen has one weight of one face.

#include <cstdint>
#include <string>
#include <string_view>

namespace apps {
namespace reader {
namespace flow {

constexpr char kHeading = '\x01';
constexpr char kLineBreak = '\v';
constexpr uint32_t kSoftHyphen = 0xAD;

// A chapter's XHTML as a flow.
std::string fromXhtml(std::string_view xhtml);

// How a text file is read: its encoding and how its line ends are meant.
struct TextStyle {
  enum class Utf16 : uint8_t { No, LittleEndian, BigEndian };
  // UTF-16 with a byte order mark at the start (what Windows' Notepad calls "Unicode"); the rest of the style is
  // decided on the text it holds.
  Utf16 utf16 = Utf16::No;
  bool windows1252 = false;   // not valid UTF-8: an older text file, read as Windows-1252 (a superset of Latin-1)
  bool unwrap = false;        // lines broken at a fixed width: a single line end is a space, a blank line a paragraph
  // Most lines longer than a line on the page (a text saved from a word processor or copied from a web page has
  // one paragraph per line, often without blank lines between them): a line end ends a paragraph.
  bool lineIsParagraph = false;
};

// Decides the style from a sample of the file's start (the first 64 KB are plenty).
TextStyle textStyleOf(std::string_view sample);

// UTF-16 bytes as UTF-8, a byte order mark at the start left out; a lone surrogate becomes U+FFFD, an odd last
// byte is dropped.
std::string utf8FromUtf16(std::string_view bytes, bool bigEndian);

// A piece of a text file as a flow. A blank line ends a paragraph and further blank lines add one empty
// paragraph; a single line end is a line break, a space when the file is unwrapped, or the end of a paragraph when
// lines are paragraphs.
std::string fromText(std::string_view text, const TextStyle& style);

// True when `text` is valid UTF-8; a sequence cut off by the end of the sample is not held against it.
bool validUtf8(std::string_view text, bool sampleMayEndInside);

}  // namespace flow
}  // namespace reader
}  // namespace apps
