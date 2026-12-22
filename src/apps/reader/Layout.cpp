#include "apps/reader/Layout.h"

#include <algorithm>
#include <cstdint>

#include "apps/reader/Flow.h"
#include "ui/Text.h"

namespace apps {
namespace reader {

namespace {

// A justified space may grow by twice its width; a line that needs more stays flush left.
constexpr int kMaxStretch = 2;

bool isLetter(uint32_t cp) {
  return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
         (cp >= 0xC0 && cp <= 0x24F && cp != 0xD7 && cp != 0xF7);
}

// A place inside a word where a line may end.
struct Break {
  size_t at;        // byte offset in the flow: the next line starts here
  bool hyphen;      // a hyphen is drawn at the end of the line
};

// A run of more letters than this is no word of a language (German law names reach about 70): it is not
// hyphenated, and its patterns would cost time for nothing.
constexpr size_t kMaxHyphenRun = 100;
// A "word" longer than this (a run without spaces, words joined by no-break spaces) is looked at only around the
// line being filled, so that every line costs about the same however long the run is.
constexpr size_t kWordWindow = 256;

// The places in the word [begin, end) of `text` where it may be broken, in order. `cutStart` and `cutEnd` say that
// the word goes on before `begin` or after `end`: a letter run cut there is only part of a word and is not
// hyphenated.
std::vector<Break> breaksOf(std::string_view text, size_t begin, size_t end, const Layout::Hyphenate& hyphenate,
                            bool cutStart = false, bool cutEnd = false) {
  std::vector<Break> out;
  bool soft = false;
  for (size_t pos = begin; pos < end;) {
    if (ui::text::decode(text, pos) == flow::kSoftHyphen) soft = true;
  }
  // The author's soft hyphens replace the patterns: they know the word.
  std::u32string run;
  std::vector<size_t> runEnds;   // byte offset after each letter of `run`
  uint32_t before = 0;
  bool runCut = cutStart;   // the first run may start before `begin`
  auto flushRun = [&](bool atEnd) {
    if (!soft && hyphenate && run.size() >= 4 && run.size() <= kMaxHyphenRun && !runCut && !(atEnd && cutEnd)) {
      const std::vector<bool> points = hyphenate(run);
      for (size_t i = 0; i + 1 < run.size() && i < points.size(); ++i)
        if (points[i]) out.push_back({runEnds[i], true});
    }
    run.clear();
    runEnds.clear();
    runCut = false;
  };
  for (size_t pos = begin; pos < end;) {
    const uint32_t cp = ui::text::decode(text, pos);
    if (isLetter(cp)) {
      run.push_back(cp);
      runEnds.push_back(pos);
    } else {
      flushRun(false);
      runCut = false;
      if (cp == flow::kSoftHyphen && pos < end) out.push_back({pos, true});
      // After a hyphen or a dash that joins two words ("Hans-Peter"): the hyphen is already there.
      if ((cp == '-' || cp == 0x2013) && isLetter(before) && pos < end) {
        size_t next = pos;
        if (isLetter(ui::text::decode(text, next))) out.push_back({pos, false});
      }
    }
    before = cp;
  }
  flushRun(true);
  // The patterns and the hyphens come in text order already, except that a run's points are added when the run
  // ends; sort by position.
  for (size_t i = 1; i < out.size(); ++i)
    for (size_t j = i; j > 0 && out[j - 1].at > out[j].at; --j) std::swap(out[j - 1], out[j]);
  return out;
}

}  // namespace

namespace {

// How far a verse that goes on starts in: half an em. A whole em left a hole on the left beside the hole the line
// before leaves on the right, and in the large size took a word's room on every such line.
int verseIndent(const ui::Font& font) { return font.glyph('M').advance / 2; }

// A dash with spaces around it ("and so it ended. \u2013"): it belongs to the word before it.
bool isLoneDash(std::string_view word) { return word == "\u2013" || word == "\u2014"; }

// The narrowest a space of a verse may become: a third narrower, rounded so that it loses less. Half of it ran
// the words of the small, bold face together.
int tightSpace(int space) { return space - space / 3; }

// Whether `text` fits into `width` with its spaces `tight` wide, looked at no further than what can fit.
bool fitsTight(const ui::Font& font, std::string_view text, int width, int tight) {
  int w = 0;
  for (size_t pos = 0; pos < text.size() && w <= width;) {
    const uint32_t cp = ui::text::decode(text, pos);
    if (cp == ' ') w += tight;
    else if (cp != flow::kSoftHyphen) w += font.glyph(cp).advance;
  }
  return w <= width;
}

}  // namespace

int measure(const ui::Font& font, std::string_view text) {
  int w = 0;
  for (size_t pos = 0; pos < text.size();) {
    const uint32_t cp = ui::text::decode(text, pos);
    if (cp != flow::kSoftHyphen) w += font.glyph(cp).advance;
  }
  return w;
}

// measure(), stopping as soon as the width passes `cap`: a long run costs no more than what can fit.
int measureCapped(const ui::Font& font, std::string_view text, int cap) {
  int w = 0;
  for (size_t pos = 0; pos < text.size() && w <= cap;) {
    const uint32_t cp = ui::text::decode(text, pos);
    if (cp != flow::kSoftHyphen) w += font.glyph(cp).advance;
  }
  return w;
}

void Layout::clear() {
  std::vector<Line>().swap(lines_);
  std::vector<size_t>().swap(pages_);
}

void Layout::build(const std::string& flow, const Style& style, Hyphenate hyphenate) {
  flow_ = &flow;
  style_ = style;
  hyphenate_ = std::move(hyphenate);
  lines_.clear();
  pages_.clear();
  pendingGap_ = 0;
  hyphenRun_ = 0;
  spaceSearchBytes_ = 0;
  size_t begin = 0;
  while (begin < flow.size()) {
    size_t end = flow.find('\n', begin);
    if (end == std::string::npos) end = flow.size();
    if (end == begin) {
      pendingGap_ = (uint16_t)(pendingGap_ + style_.body->lineHeight() + style_.leading);   // an empty paragraph: a blank line
    } else {
      const bool heading = flow[begin] == flow::kHeading;
      paragraph(heading ? begin + 1 : begin, end, heading);
    }
    begin = end + 1;
  }
  paginate();
}

void Layout::paragraph(size_t begin, size_t end, bool heading) {
  const int lh = style_.body->lineHeight() + style_.leading;
  pendingGap_ = (uint16_t)(pendingGap_ + (heading ? lh : lh / 2));
  // Searched within the paragraph only: a search to the end of the flow for every paragraph made a chapter's
  // layout take the square of its length.
  const std::string_view para(flow_->data(), end);
  const bool verse = !heading && para.find(flow::kLineBreak, begin) != std::string_view::npos;
  size_t from = begin;
  while (from <= end) {
    size_t to = para.find(flow::kLineBreak, from);
    if (to == std::string_view::npos) to = end;
    if (to == from) {
      pendingGap_ = (uint16_t)(pendingGap_ + lh);   // two breaks in a row: a blank line inside the paragraph
    } else {
      segment(from, to, heading, verse);
    }
    from = to + 1;
  }
  if (heading) pendingGap_ = (uint16_t)(lh / 2);
}

void Layout::emit(size_t start, size_t end, uint8_t flags) {
  Line line;
  line.start = (uint32_t)start;
  line.end = (uint32_t)end;
  line.gap = pendingGap_;
  line.flags = flags;
  pendingGap_ = 0;
  lines_.push_back(line);
  hyphenRun_ = (flags & kHyphen) || (end < flow_->size() && end > start && (*flow_)[end - 1] == '-') ? hyphenRun_ + 1 : 0;
}

// One run of text between forced breaks, filled greedily line by line.
void Layout::segment(size_t begin, size_t end, bool heading, bool verse) {
  const std::string_view text(flow_->data(), end);   // nothing after the run is ever looked at
  const ui::Font& font = heading ? *style_.heading : *style_.body;
  const int space = font.glyph(' ').advance;
  const int hyphenWidth = font.glyph('-').advance;
  const uint8_t justify = heading || verse ? 0 : kJustify;

  size_t pos = begin;
  // The next space at or after `pos`: searched again only once `pos` has passed it, so that a long run without
  // spaces is read once, not once for every line.
  size_t nextSpace = 0;
  bool spaceKnown = false;
  while (pos < end) {
    // A line: words from `pos` while they fit.
    const bool goesOn = verse && pos != begin;
    const uint8_t base = (uint8_t)((heading ? kHeading : 0) | (goesOn ? kIndent : 0));
    const int width = style_.width - (goesOn ? verseIndent(font) : 0);
    const size_t lineStart = pos;
    if (verse && !heading && measureCapped(font, text.substr(pos, end - pos), width) > width &&
        fitsTight(font, text.substr(pos, end - pos), width, tightSpace(space))) {
      emit(lineStart, end, (uint8_t)(base | kTight));
      return;
    }
    int x = 0;
    int words = 0;
    size_t lineEnd = pos;
    size_t lastWord = pos;      // where the line's last word starts
    size_t beforeLast = pos;    // where the line ends without it
    bool done = false;
    while (!done) {
      if (!spaceKnown || nextSpace < pos) {
        nextSpace = text.find(' ', pos);
        if (nextSpace == std::string_view::npos) nextSpace = text.size();
        spaceSearchBytes_ += nextSpace - pos;
        if (nextSpace > end) nextSpace = end;
        spaceKnown = true;
      }
      const size_t wordEnd = nextSpace;
      const int gap = words ? space : 0;
      const int w = measureCapped(font, text.substr(pos, wordEnd - pos), width - x - gap);
      if (x + gap + w <= width) {
        x += gap + w;
        ++words;
        beforeLast = lineEnd;
        lastWord = pos;
        lineEnd = wordEnd;
        if (wordEnd >= end) {
          emit(lineStart, lineEnd, base);   // the end of the run: flush left
          return;
        }
        pos = wordEnd + 1;
        continue;
      }
      // The word does not fit. A dash standing alone does not start a line: the word before it goes over with it.
      if (words >= 2 && isLoneDash(text.substr(pos, wordEnd - pos))) {
        emit(lineStart, beforeLast, (uint8_t)(base | justify));
        pos = lastWord;
        break;
      }
      // Break inside it when the line is short, else end the line before it.
      const int room = width - x - gap;
      const int gaps = words - 1;
      const bool loose = words == 0 || gaps == 0 || width - x > gaps * space;
      const bool mayBreak = words == 0 || (!verse && loose && hyphenRun_ < 2);
      if (mayBreak) {
        // The breaks of the whole word, also when the line starts in its middle: the patterns need all of it. A word
        // longer than kWordWindow is looked at only from the line's start to a little past what fits.
        size_t wordStart = pos;
        while (wordStart > begin && text[wordStart - 1] != ' ' && pos - wordStart < kWordWindow) --wordStart;
        bool cutStart = wordStart > begin && text[wordStart - 1] != ' ';
        if (cutStart) {
          // The window starts inside the run (words joined by no-break spaces): it starts instead where the
          // letters of the word the line begins in start, so that this word is still hyphenated; only a run of
          // letters too long for a word stays cut.
          size_t runStart = pos;
          size_t letters = 0;
          while (runStart > begin && letters <= kMaxHyphenRun) {
            size_t prev = runStart - 1;
            while (prev > begin && (static_cast<uint8_t>(text[prev]) & 0xC0) == 0x80) --prev;
            size_t at = prev;
            if (!isLetter(ui::text::decode(text, at))) break;
            runStart = prev;
            ++letters;
          }
          cutStart = letters > kMaxHyphenRun;
          wordStart = cutStart ? pos : runStart;
        }
        size_t windowEnd = wordEnd;
        bool cutEnd = false;
        if (wordEnd - wordStart > kWordWindow) {
          windowEnd = pos + ui::text::fit(font, text.substr(pos, wordEnd - pos), room);
          windowEnd = std::min(wordEnd, windowEnd + kMaxHyphenRun * 2);
          while (windowEnd < wordEnd && (static_cast<uint8_t>(text[windowEnd]) & 0xC0) == 0x80) ++windowEnd;
          cutEnd = windowEnd < wordEnd;
        }
        const std::vector<Break> breaks = breaksOf(text, wordStart, windowEnd, hyphenate_, cutStart, cutEnd);
        // The last break that fits, measured once from the line's start onwards.
        size_t chosen = SIZE_MAX;
        size_t cursor = pos;
        int used = 0;
        for (size_t i = 0; i < breaks.size(); ++i) {
          const Break& b = breaks[i];
          if (b.at <= pos) continue;
          used += measure(font, text.substr(cursor, b.at - cursor));
          cursor = b.at;
          if (used > room) break;
          if (used + (b.hyphen ? hyphenWidth : 0) <= room) chosen = i;
        }
        if (chosen != SIZE_MAX) {
          const Break& b = breaks[chosen];
          emit(lineStart, b.at, (uint8_t)(base | (b.hyphen ? kHyphen : 0) | justify));
          pos = b.at;
          break;
        }
      }
      if (words == 0) {
        // Wider than a line and nowhere to break: cut where the column ends, at least one character.
        size_t cut = pos + ui::text::fit(font, text.substr(pos, wordEnd - pos), width);
        if (cut == pos) ui::text::decode(text, cut);
        emit(lineStart, cut, base);
        pos = cut;
        done = true;
        break;
      }
      emit(lineStart, lineEnd, (uint8_t)(base | justify));
      done = true;
    }
  }
}

int Layout::indent(const Line& line) const {
  return (line.flags & kIndent) ? verseIndent(*style_.body) : 0;
}

int Layout::lineHeight(const Line& line) const {
  return (line.flags & kHeading) ? style_.heading->lineHeight() : style_.body->lineHeight() + style_.leading;
}

void Layout::paginate() {
  pages_.clear();
  if (lines_.empty()) {
    pages_.push_back(0);
    return;
  }
  size_t first = 0;
  int y = 0;
  pages_.push_back(0);
  for (size_t i = 0; i < lines_.size(); ++i) {
    const int h = lineHeight(lines_[i]) + (i == first ? 0 : lines_[i].gap);
    if (i > first && y + h > style_.height) {
      // A verse is not cut by the page: its first line goes over with the lines it goes on in, unless it began at
      // the top of this page (it is longer than a page and goes on where the page ends). A heading at the foot of the
      // page goes over with the text it heads.
      size_t start = i;
      while (start > first && (lines_[start].flags & kIndent)) --start;
      if (start == first) start = i;
      while (start > first + 1 && (lines_[start - 1].flags & kHeading)) --start;
      first = start;
      pages_.push_back(first);
      y = 0;
      for (size_t k = first; k <= i; ++k) y += lineHeight(lines_[k]) + (k == first ? 0 : lines_[k].gap);
      continue;
    }
    y += h;
  }
}

uint32_t Layout::pageStart(size_t page) const {
  if (lines_.empty() || page >= pages_.size()) return 0;
  return lines_[pages_[page]].start;
}

size_t Layout::pageOf(uint32_t offset) const {
  size_t page = 0;
  for (size_t p = 1; p < pages_.size(); ++p) {
    if (pageStart(p) > offset) break;
    page = p;
  }
  return page;
}

std::string Layout::lineText(size_t index) const {
  const Line& line = lines_[index];
  std::string out;
  const std::string_view text(*flow_);
  for (size_t pos = line.start; pos < line.end;) {
    const size_t at = pos;
    if (ui::text::decode(text, pos) != flow::kSoftHyphen) out.append(text.substr(at, pos - at));
  }
  if (line.flags & kHyphen) out += '-';
  return out;
}

int Layout::lineWidth(size_t index) const {
  const Line& line = lines_[index];
  const ui::Font& font = (line.flags & kHeading) ? *style_.heading : *style_.body;
  const int natural = measure(font, lineText(index));
  if (line.flags & kTight) return indent(line) + std::min(natural, style_.width - indent(line));
  if (!(line.flags & kJustify)) return indent(line) + natural;
  int spaces = 0;
  for (size_t i = line.start; i < line.end; ++i)
    if ((*flow_)[i] == ' ') ++spaces;
  const int extra = style_.width - natural;
  const int space = font.glyph(' ').advance;
  return spaces && extra <= kMaxStretch * spaces * space ? style_.width : natural;
}

void Layout::drawPage(ui::Display& display, size_t page, int x0, int y0) const {
  if (page >= pages_.size()) return;
  const std::string_view text(*flow_);
  int y = y0;
  for (size_t i = firstLine(page); i < endLine(page); ++i) {
    const Line& line = lines_[i];
    if (i != firstLine(page)) y += line.gap;
    const ui::Font& font = (line.flags & kHeading) ? *style_.heading : *style_.body;
    const int space = font.glyph(' ').advance;
    // The words of the line and the space to share out.
    std::vector<std::string> words;
    size_t from = line.start;
    while (from <= line.end) {
      size_t to = text.find(' ', from);
      if (to == std::string_view::npos || to > line.end) to = line.end;
      std::string word;
      for (size_t pos = from; pos < to;) {
        const size_t at = pos;
        if (ui::text::decode(text, pos) != flow::kSoftHyphen) word.append(text.substr(at, pos - at));
      }
      words.push_back(std::move(word));
      from = to + 1;
    }
    if (line.flags & kHyphen) words.back() += '-';
    int natural = 0;
    for (size_t w = 0; w < words.size(); ++w) natural += measure(font, words[w]) + (w ? space : 0);
    const int gaps = (int)words.size() - 1;
    int extra = 0;
    if ((line.flags & kJustify) && gaps > 0 && style_.width - natural <= kMaxStretch * gaps * space) extra = style_.width - natural;
    // A tight verse: its spaces lose what it is too wide, the first ones a pixel more than the others.
    if ((line.flags & kTight) && gaps > 0) extra = std::min(0, style_.width - indent(line) - natural);
    int x = x0 + indent(line);
    if (line.flags & kHeading) x = x0 + (style_.width - natural) / 2;
    for (size_t w = 0; w < words.size(); ++w) {
      if (w) {
        x += space;
        // The extra pixels go to the first gaps one more than to the others.
        if (gaps && extra >= 0) x += extra / gaps + ((int)w <= extra % gaps ? 1 : 0);
        if (gaps && extra < 0) x -= -extra / gaps + ((int)w <= -extra % gaps ? 1 : 0);
      }
      x += ui::text::draw(display, font, x, y, words[w]);
    }
    y += lineHeight(line);
  }
}

}  // namespace reader
}  // namespace apps
