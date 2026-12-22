#pragma once

// Setting a flow (Flow.h) in lines and pages for the panel (D-83): what makes the reader read well.
//
//   * Lines are justified: the room left in a line is shared out over its spaces, pixel by pixel. The last line of
//     a paragraph and a line whose spaces would grow to more than three times their width stays flush left,
//     because big holes read worse than a ragged edge.
//   * A paragraph with forced line breaks is verse (a poem, a song, an address): it is set flush left and its words
//     are not hyphenated. A verse a little too long for the column is set with its spaces narrowed, by up to a
//     third, so that it stays one line; a verse longer still goes on in a line indented by half an em,
//     so that the reader still sees where each verse begins, and on the same page. A verse broken in two leaves a line with a word or two and
//     a hole beside it, and in a narrow column that is most verses of a poem (the owner, 2026-12-22).
//   * A word that does not fit is broken where the book allows it: at a soft hyphen, after a hyphen it already has,
//     or at a hyphenation point of its language (Liang's patterns, Hyphenator.h), with a hyphen drawn at the end.
//     A break is only made when the line would otherwise be loose (its spaces more than twice as wide), and never
//     on more than two lines in a row. A word wider than a whole line is cut where it must.
//   * A dash standing alone between spaces never starts a line: the word before it goes over with it.
//   * Headings are centred in the heading face, with room above and below, and are never left alone at the foot
//     of a page.
//   * Paragraphs are apart by half a line; an empty paragraph is a blank line. Space at the top of a page is
//     dropped.
//
// A page is identified by the byte offset of its first line in the flow, so the place in a book survives a change
// of the text size: the page that holds that offset is shown again.

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "ui/Display.h"
#include "ui/Font.h"

namespace apps {
namespace reader {

class Layout {
public:
  // Where the word may be broken: entry i true means a hyphen may stand after letter i. `letters` is one run of
  // letters of a word.
  using Hyphenate = std::function<std::vector<bool>(std::u32string_view letters)>;

  struct Style {
    const ui::Font* body = nullptr;
    const ui::Font* heading = nullptr;
    int width = 0;    // of the text column
    int height = 0;   // of a page
    int leading = 0;  // pixels the body's lines stand further apart than its font says
  };

  struct Line {
    uint32_t start = 0;   // byte range in the flow
    uint32_t end = 0;
    uint16_t gap = 0;     // pixels above the line, when it is not the first of its page
    uint8_t flags = 0;
  };
  static constexpr uint8_t kHeading = 1;   // set in the heading face, centred
  static constexpr uint8_t kHyphen = 2;    // a hyphen is drawn after the line's last character
  static constexpr uint8_t kJustify = 4;   // the spaces are widened to fill the column
  static constexpr uint8_t kIndent = 8;    // a verse goes on: the line starts half an em in
  static constexpr uint8_t kTight = 16;    // a verse set with narrower spaces, to stay one line

  // Lays out the whole flow. `hyphenate` may be empty: then words break only where the text itself allows it.
  void build(const std::string& flow, const Style& style, Hyphenate hyphenate);
  // Gives back the memory of the lines and pages; pageCount() is 0 until the next build().
  void clear();

  size_t pageCount() const { return pages_.size(); }
  // Bytes the last build() read in looking for the next space: about the flow's size, never the square of a run
  // without spaces (its tests hold it to that).
  uint64_t spaceSearchBytes() const { return spaceSearchBytes_; }
  // The byte offset in the flow where a page starts.
  uint32_t pageStart(size_t page) const;
  // The page that holds `offset` (the last page that starts at or before it).
  size_t pageOf(uint32_t offset) const;

  // Draws a page with the top-left corner of its column at (x, y).
  void drawPage(ui::Display& display, size_t page, int x, int y) const;

  const std::vector<Line>& lines() const { return lines_; }
  // The lines of a page, as indices into lines().
  size_t firstLine(size_t page) const { return pages_[page]; }
  size_t endLine(size_t page) const { return page + 1 < pages_.size() ? pages_[page + 1] : lines_.size(); }

  // The text of a line as drawn: soft hyphens dropped, the hyphen added. For the tests.
  std::string lineText(size_t line) const;
  // The width a line takes when drawn, from the column's left edge, justification and indent included. For the tests.
  int lineWidth(size_t line) const;

private:
  void paragraph(size_t begin, size_t end, bool heading);
  void segment(size_t begin, size_t end, bool heading, bool verse);
  void emit(size_t start, size_t end, uint8_t flags);
  void paginate();
  int lineHeight(const Line& line) const;
  int indent(const Line& line) const;   // pixels the line starts in from the column's left edge

  const std::string* flow_ = nullptr;
  Style style_;
  Hyphenate hyphenate_;
  std::vector<Line> lines_;
  std::vector<size_t> pages_;
  uint64_t spaceSearchBytes_ = 0;
  uint16_t pendingGap_ = 0;
  int hyphenRun_ = 0;   // lines in a row that end in a break inside a word
};

// Width of UTF-8 text in a font, soft hyphens left out.
int measure(const ui::Font& font, std::string_view text);

}  // namespace reader
}  // namespace apps
