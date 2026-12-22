// The book reader's typesetting (D-83): justified lines, hyphenation where a line would be loose and never on more
// than two lines in a row, soft hyphens before the patterns, verse flush left, headings kept with their text,
// and pages found again by a byte offset.
// allow-non-english: the books under test are German.

#include <unity.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>

#include <apps/reader/Flow.h>
#include <apps/reader/Hyphenator.h>
#include <apps/reader/Layout.h>
#include <ui/Fonts.h>

using namespace apps::reader;

void setUp() {}
void tearDown() {}

namespace {

const std::string H(1, flow::kHeading);
const std::string BR(1, flow::kLineBreak);

Layout::Hyphenate german() {
  return [](std::u32string_view w) { return hyphenate(HyphenLanguage::German, w); };
}

Layout::Style style(int width, int height = 1000) {
  Layout::Style s;
  s.body = &ui::font(ui::FontSize::Text);
  s.heading = &ui::font(ui::FontSize::Tile);
  s.width = width;
  s.height = height;
  return s;
}

const char* kProse =
    "Es war einmal ein armer Holzhacker, der wohnte mit seiner Frau und seinen zwei Kindern vor einem grossen Walde. "
    "Das Knaebchen hiess Haensel und das Maedchen Gretel. Er hatte wenig zu beissen und zu brechen, und einmal, als "
    "grosse Teuerung ins Land kam, konnte er auch das taegliche Brot nicht mehr schaffen. Wie er sich nun abends im "
    "Bette Gedanken machte und sich vor Sorgen herumwaelzte, seufzte er und sprach zu seiner Frau.\n";

// The text of all lines, hyphens at breaks taken out again: what the reader reads.
std::string joined(const Layout& layout) {
  std::string out;
  bool broken = false;   // the line before ended inside a word
  for (size_t i = 0; i < layout.lines().size(); ++i) {
    std::string t = layout.lineText(i);
    if (!out.empty() && !broken && out.back() != '-') out += ' ';
    broken = layout.lines()[i].flags & Layout::kHyphen;
    if (broken) t.pop_back();
    out += t;
  }
  return out;
}

std::string withoutSoftHyphens(std::string s) {
  for (size_t at; (at = s.find("\xc2\xad")) != std::string::npos;) s.erase(at, 2);
  return s;
}

void assertEveryLineFits(const Layout& layout, int width) {
  for (size_t i = 0; i < layout.lines().size(); ++i) TEST_ASSERT_TRUE_MESSAGE(layout.lineWidth(i) <= width, layout.lineText(i).c_str());
}

}  // namespace

void test_prose_is_justified_except_its_last_line() {
  const std::string flow = kProse;
  Layout layout;
  layout.build(flow, style(228), german());
  const auto& lines = layout.lines();
  TEST_ASSERT_TRUE(lines.size() > 5);
  int justified = 0;
  const ui::Font& font = ui::font(ui::FontSize::Text);
  const int space = font.glyph(' ').advance;
  for (size_t i = 0; i + 1 < lines.size(); ++i) {
    TEST_ASSERT_TRUE(lines[i].flags & Layout::kJustify);
    if (layout.lineWidth(i) == 228) {
      ++justified;
      continue;
    }
    // Left ragged only when its spaces would have grown to more than three times their width.
    const std::string t = layout.lineText(i);
    const int spaces = (int)std::count(t.begin(), t.end(), ' ');
    TEST_ASSERT_TRUE_MESSAGE(228 - measure(font, t) > 2 * spaces * space, t.c_str());
  }
  TEST_ASSERT_TRUE(justified >= (int)lines.size() / 2);
  TEST_ASSERT_FALSE(lines.back().flags & Layout::kJustify);
  TEST_ASSERT_TRUE(layout.lineWidth(lines.size() - 1) < 228);
  assertEveryLineFits(layout, 228);
  // Nothing lost or doubled.
  std::string expected = kProse;
  expected.pop_back();
  TEST_ASSERT_EQUAL_STRING(expected.c_str(), joined(layout).c_str());
}

void test_a_narrow_column_hyphenates_but_never_three_lines_in_a_row() {
  // Long words that each fit in the column: a break inside one is a choice, made on two lines in a row at most.
  std::string flow;
  for (int i = 0; i < 6; ++i)
    flow += "Haustuerschluessel Fensterbankbretter Gartenzaunpfosten Kuechentischdecke Schreibtischlampe "
            "Bilderrahmenleiste Kinderzimmertuer Wohnzimmerfenster ";
  flow.back() = '\n';
  const int width = 228;
  for (size_t a = 0, b; a + 1 < flow.size(); a = b + 1) {
    b = flow.find_first_of(" \n", a);
    TEST_ASSERT_TRUE(measure(ui::font(ui::FontSize::Text), flow.substr(a, b - a)) <= width);
  }
  Layout layout;
  layout.build(flow, style(width), german());
  int hyphens = 0, run = 0, longest = 0;
  for (const Layout::Line& line : layout.lines()) {
    const bool h = line.flags & Layout::kHyphen;
    hyphens += h;
    run = h ? run + 1 : 0;
    if (run > longest) longest = run;
  }
  TEST_ASSERT_TRUE(hyphens > 3);
  TEST_ASSERT_EQUAL_INT(2, longest);
  assertEveryLineFits(layout, width);
  std::string expected = flow;
  expected.pop_back();
  TEST_ASSERT_EQUAL_STRING(expected.c_str(), joined(layout).c_str());
}

void test_a_word_longer_than_the_column_breaks_as_often_as_it_must() {
  const std::string flow = "Rindfleischetikettierungsueberwachungsaufgabenuebertragungsgesetz\n";
  Layout layout;
  layout.build(flow, style(100), german());
  TEST_ASSERT_TRUE(layout.lines().size() >= 4);
  for (size_t i = 0; i + 1 < layout.lines().size(); ++i) TEST_ASSERT_TRUE(layout.lines()[i].flags & Layout::kHyphen);
  assertEveryLineFits(layout, 100);
  TEST_ASSERT_EQUAL_STRING("Rindfleischetikettierungsueberwachungsaufgabenuebertragungsgesetz", joined(layout).c_str());
}

void test_without_patterns_words_are_not_broken() {
  // The counter-check: the same prose with no hyphenation has no hyphens added.
  const std::string flow = kProse;
  Layout layout;
  layout.build(flow, style(140), Layout::Hyphenate());
  for (const Layout::Line& line : layout.lines()) TEST_ASSERT_FALSE(line.flags & Layout::kHyphen);
  assertEveryLineFits(layout, 140);
}

void test_soft_hyphens_win_over_the_patterns() {
  // "Ur-gross-va-ter" by the author; the patterns would also allow other places.
  const std::string flow = "Ur\xc2\xadgross\xc2\xadvater Ur\xc2\xadgross\xc2\xadvater Ur\xc2\xadgross\xc2\xadvater\n";
  Layout layout;
  layout.build(flow, style(110), german());
  for (size_t i = 0; i < layout.lines().size(); ++i) {
    if (!(layout.lines()[i].flags & Layout::kHyphen)) continue;
    const std::string t = layout.lineText(i);
    TEST_ASSERT_TRUE_MESSAGE(t.size() >= 3 && (t.compare(t.size() - 3, 3, "Ur-") == 0 || t.compare(t.size() - 6, 6, "gross-") == 0),
                             t.c_str());
  }
  TEST_ASSERT_EQUAL_STRING(withoutSoftHyphens(flow.substr(0, flow.size() - 1)).c_str(), joined(layout).c_str());
}

void test_an_existing_hyphen_is_a_break_without_a_new_one() {
  const std::string flow = "Hans-Peter-Wilhelm-Friedrich Hans-Peter-Wilhelm-Friedrich\n";
  Layout layout;
  layout.build(flow, style(90), Layout::Hyphenate());
  bool sawBreakAtHyphen = false;
  for (size_t i = 0; i + 1 < layout.lines().size(); ++i) {
    const std::string t = layout.lineText(i);
    TEST_ASSERT_TRUE(t.find("--") == std::string::npos);
    if (t.back() == '-' && !(layout.lines()[i].flags & Layout::kHyphen)) sawBreakAtHyphen = true;
  }
  TEST_ASSERT_TRUE(sawBreakAtHyphen);
}

void test_verse_is_flush_left_unhyphenated_and_indented_when_it_goes_on() {
  const std::string flow = "Wer reitet so spaet durch Nacht und Wind?" + BR + "Es ist der Vater mit seinem Kind;\n";
  Layout layout;
  layout.build(flow, style(150), german());
  const auto& lines = layout.lines();
  TEST_ASSERT_TRUE(lines.size() >= 3);
  TEST_ASSERT_FALSE(lines[0].flags & Layout::kIndent);
  int indented = 0;
  for (size_t i = 0; i < lines.size(); ++i) {
    TEST_ASSERT_FALSE(lines[i].flags & (Layout::kJustify | Layout::kHyphen));
    indented += (lines[i].flags & Layout::kIndent) != 0;
  }
  TEST_ASSERT_TRUE(indented >= 1);
  // The second verse starts a line of its own, not indented.
  bool second = false;
  for (size_t i = 0; i < lines.size(); ++i)
    if (layout.lineText(i).rfind("Es ist", 0) == 0) second = !(lines[i].flags & Layout::kIndent);
  TEST_ASSERT_TRUE(second);
  assertEveryLineFits(layout, 150);
}

// Every justified line needed its spaces to grow by at most twice their width; a looser line stays ragged (above).
void test_a_justified_line_never_stretches_its_spaces_more_than_three_times() {
  std::string flow;
  for (int i = 0; i < 4; ++i) flow += std::string(kProse).substr(0, std::string(kProse).size() - 1) + " ";
  flow.back() = '\n';
  const ui::Font& font = ui::font(ui::FontSize::Text);
  const int space = font.glyph(' ').advance;
  for (int width : {150, 190, 228}) {
    Layout layout;
    layout.build(flow, style(width), german());
    int justified = 0;
    for (size_t i = 0; i < layout.lines().size(); ++i) {
      if (!(layout.lines()[i].flags & Layout::kJustify) || layout.lineWidth(i) != width) continue;
      ++justified;
      const std::string t = layout.lineText(i);
      const int spaces = (int)std::count(t.begin(), t.end(), ' ');
      TEST_ASSERT_TRUE_MESSAGE(spaces > 0 && width - measure(font, t) <= 2 * spaces * space, t.c_str());
    }
    TEST_ASSERT_TRUE(justified > 5);
  }
}

// A word is broken only where the line would otherwise be loose: the whole words of a line that ends in a break
// would have needed their spaces to grow by more than their width.
void test_a_word_is_broken_only_where_the_line_would_be_loose() {
  // Short words before long ones: many lines are nearly full when a long word comes, where a break would be easy
  // but is not wanted.
  std::string flow = std::string(kProse).substr(0, std::string(kProse).size() - 1) + " ";
  for (int i = 0; i < 6; ++i)
    flow += "Es war so, da kam er mit dem Haustuerschluessel und dem Fensterbankbrett an den Gartenzaunpfosten. "
            "Da sah er es an, und so ging er zu der Kuechentischdecke und zum Wohnzimmerfenster hin. ";
  flow.back() = '\n';
  const ui::Font& font = ui::font(ui::FontSize::Text);
  const int space = font.glyph(' ').advance;
  int checked = 0;
  for (int width = 150; width <= 240; width += 6) {
    Layout layout;
    layout.build(flow, style(width), german());
    for (size_t i = 0; i < layout.lines().size(); ++i) {
      if (!(layout.lines()[i].flags & Layout::kHyphen)) continue;
      std::string t = layout.lineText(i);
      const size_t last = t.rfind(' ');
      if (last == std::string::npos) continue;   // one word alone: always loose
      const std::string head = t.substr(0, last);
      const int gaps = (int)std::count(head.begin(), head.end(), ' ');
      ++checked;
      TEST_ASSERT_TRUE_MESSAGE(gaps == 0 || width - measure(font, head) > gaps * space, t.c_str());
    }
  }
  TEST_ASSERT_TRUE(checked > 3);
}

// The rule itself, measured out: a line of many short words with just enough room left for "Haus-" is tight (its
// spaces need not grow much), so the long word goes to the next line whole; after a single word the same room is
// loose, and the word is broken there.
void test_a_tight_line_does_not_break_the_next_word_a_loose_one_does() {
  const ui::Font& font = ui::font(ui::FontSize::Text);
  const int space = font.glyph(' ').advance;
  const std::string word = "Haustuerschluessel";
  const int fragment = measure(font, "Haus-");
  // tight: 20 words "da", 19 gaps; what is left is less than a space per gap
  std::string head;
  for (int i = 0; i < 20; ++i) head += (i ? " da" : "da");
  int width = measure(font, head) + space + fragment + 1;
  TEST_ASSERT_TRUE(width - measure(font, head) <= 19 * space);
  const std::string tightFlow = head + " " + word + " und noch mehr Worte\n";   // a layout keeps a pointer to its flow
  Layout tight;
  tight.build(tightFlow, style(width), german());
  TEST_ASSERT_FALSE_MESSAGE(tight.lines()[0].flags & Layout::kHyphen, tight.lineText(0).c_str());
  TEST_ASSERT_EQUAL_STRING(head.c_str(), tight.lineText(0).c_str());
  // loose: one short word and the same room after it
  width = measure(font, "da") + space + fragment + 1;
  const std::string looseFlow = "da " + word + " und noch mehr Worte\n";
  Layout loose;
  loose.build(looseFlow, style(width), german());
  TEST_ASSERT_TRUE_MESSAGE(loose.lines()[0].flags & Layout::kHyphen, loose.lineText(0).c_str());
  TEST_ASSERT_EQUAL_STRING("da Haus-", loose.lineText(0).c_str());
}

// The guard of verse: the long words of the narrow-column test, as a verse, are never hyphenated.
void test_verse_is_never_hyphenated_even_where_prose_would_be() {
  std::string words;
  for (int i = 0; i < 6; ++i)
    words += "Haustuerschluessel Fensterbankbretter Gartenzaunpfosten Kuechentischdecke Schreibtischlampe "
             "Bilderrahmenleiste Kinderzimmertuer Wohnzimmerfenster ";
  words.pop_back();
  const std::string proseFlow = words + "\n", verseFlow = "Ein Vers" + BR + words + "\n";
  Layout prose, verse;
  prose.build(proseFlow, style(228), german());
  verse.build(verseFlow, style(228), german());
  int proseHyphens = 0, verseHyphens = 0;
  for (const Layout::Line& l : prose.lines()) proseHyphens += (l.flags & Layout::kHyphen) != 0;
  for (const Layout::Line& l : verse.lines()) verseHyphens += (l.flags & Layout::kHyphen) != 0;
  TEST_ASSERT_TRUE(proseHyphens > 3);   // the same words as prose are broken: the verse below is the counter-check
  TEST_ASSERT_EQUAL_INT(0, verseHyphens);
}

namespace {

// The best of three times to lay out `flow`, in seconds.
double layoutSeconds(const std::string& flow, Layout::Hyphenate hyphenate) {
  double best = 1e9;
  for (int i = 0; i < 3; ++i) {
    const auto t0 = std::chrono::steady_clock::now();
    Layout layout;
    layout.build(flow, style(228), hyphenate);
    best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  }
  return best;
}

}  // namespace

// The time grows with the length of a chapter, not with its square or cube: a chapter of a megabyte, a run of
// letters without a space and words joined by no-break spaces all lay out at about the same cost per byte. Four
// times the text must take less than eight times as long (the square would be sixteen, the cube sixty-four).
void test_layout_time_grows_linearly_with_the_text() {
  std::string paragraph = std::string(kProse);
  paragraph.pop_back();
  auto prose = [&](size_t bytes) {
    std::string out;
    while (out.size() < bytes) out += paragraph + "\n";
    return out;
  };
  auto run = [](size_t bytes, const std::string& joint) {
    std::string out;
    while (out.size() < bytes) out += "Holzhacker" + joint;
    return out + "\n";
  };
  auto shortParagraphs = [](size_t bytes) {
    std::string out;
    while (out.size() < bytes) out += "Ein Wort.\n";
    return out;
  };
  const std::string nbsp = "\xc2\xa0";
  struct Case { const char* name; std::string small, large; };
  const Case cases[] = {
      {"prose", prose(256 * 1024), prose(1024 * 1024)},
      {"short paragraphs", shortParagraphs(256 * 1024), shortParagraphs(1024 * 1024)},
      {"no space", run(16 * 1024, ""), run(64 * 1024, "")},
      {"no-break spaces", run(16 * 1024, nbsp), run(64 * 1024, nbsp)},
  };
  for (const Case& c : cases) {
    const double small = std::max(layoutSeconds(c.small, german()), 0.002);
    const double large = layoutSeconds(c.large, german());
    char what[120];
    snprintf(what, sizeof(what), "%s: %.4f s, then %.4f s for four times the text", c.name, small, large);
    TEST_ASSERT_TRUE_MESSAGE(large < 8 * small, what);
    TEST_ASSERT_TRUE_MESSAGE(large < 5.0, what);
  }
}

// Words joined by no-break spaces into a chain longer than the window a word is looked at in: a line that ends
// inside a word ends with a hyphen, however far into the chain the word starts. The counter-check: a run of letters
// too long for a word is cut at the column's edge.
void test_words_deep_in_a_chain_of_no_break_spaces_are_still_hyphenated() {
  const std::string nbsp = "\xc2\xa0";
  const char* words[] = {"Holzhacker", "Teuerung", "Gedanken", "herumwaelzte", "Knaebchen", "Maedchen",
                         "Donaudampfschifffahrtsgesellschaftskapitaen", "schaffen",
                         "Rindfleischetikettierungsueberwachungsaufgabenuebertragungsgesetz", "einmal",
                         "Kindern", "Walde"};
  std::string flow;
  for (int i = 0; i < 300; ++i) flow += std::string(i ? nbsp : "") + words[i % 12];
  flow += "\n";
  auto isLetterByte = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
  for (ui::FontSize size : {ui::FontSize::Text, ui::FontSize::BookLarge, ui::FontSize::BookSmall}) {
    Layout::Style st = style(228);
    st.body = &ui::font(size);
    Layout layout;
    layout.build(flow, st, german());
    int cuts = 0;
    int hyphens = 0;
    for (size_t i = 0; i + 1 < layout.lines().size(); ++i) {
      const Layout::Line& l = layout.lines()[i];
      if (l.flags & Layout::kHyphen) ++hyphens;
      else if (isLetterByte(flow[l.end - 1]) && isLetterByte(flow[layout.lines()[i + 1].start])) ++cuts;
    }
    char what[80];
    snprintf(what, sizeof(what), "%d cuts, %d hyphens", cuts, hyphens);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, cuts, what);
    TEST_ASSERT_TRUE_MESSAGE(hyphens > 10, what);
    assertEveryLineFits(layout, 228);
  }
  // The counter-check: letters alone, longer than any word.
  const std::string letters = std::string(2000, 'x') + "\n";
  Layout layout;
  layout.build(letters, style(228), german());
  for (const Layout::Line& l : layout.lines()) TEST_ASSERT_FALSE(l.flags & Layout::kHyphen);
  TEST_ASSERT_TRUE(layout.lines().size() > 10);
}

// Each byte is read about once in looking for the next space, however many lines a run without one fills: the
// search does not start again at every line (on the device, the square of a long run is minutes).
void test_the_next_space_is_looked_for_once_in_a_long_run() {
  std::string run;
  while (run.size() < 128 * 1024) run += "Holzhacker";
  const std::string flow = "Ein Wort " + run + " und noch eins\n" + kProse;
  for (int width : {30, 228}) {
    Layout layout;
    layout.build(flow, style(width), german());
    TEST_ASSERT_TRUE(layout.lines().size() > 400);
    TEST_ASSERT_TRUE_MESSAGE(layout.spaceSearchBytes() <= 2 * flow.size(), std::to_string(layout.spaceSearchBytes()).c_str());
  }
}

void test_a_word_wider_than_the_column_is_cut() {
  const std::string flow = "Xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\n";
  Layout layout;
  layout.build(flow, style(60), Layout::Hyphenate());
  TEST_ASSERT_TRUE(layout.lines().size() > 1);
  assertEveryLineFits(layout, 60);
}

void test_a_heading_is_never_left_alone_at_the_foot_of_a_page() {
  std::string flow;
  for (int i = 0; i < 12; ++i) flow += H + "Kapitel " + std::to_string(i) + "\n" + kProse;
  for (int height : {150, 170, 190, 210, 230, 250}) {
    Layout layout;
    layout.build(flow, style(228, height), german());
    TEST_ASSERT_TRUE(layout.pageCount() > 3);
    for (size_t p = 0; p + 1 < layout.pageCount(); ++p) {
      const size_t last = layout.endLine(p) - 1;
      TEST_ASSERT_FALSE_MESSAGE(layout.lines()[last].flags & Layout::kHeading, layout.lineText(last).c_str());
    }
  }
}

void test_pages_are_found_again_by_offset_after_a_size_change() {
  std::string flow;
  for (int i = 0; i < 6; ++i) flow += kProse;
  Layout small, large;
  small.build(flow, style(228, 200), german());
  Layout::Style big = style(228, 200);
  big.body = &ui::font(ui::FontSize::BookLarge);
  large.build(flow, big, german());
  TEST_ASSERT_TRUE(large.pageCount() > small.pageCount());
  for (size_t p = 0; p < small.pageCount(); ++p) {
    TEST_ASSERT_EQUAL_size_t(p, small.pageOf(small.pageStart(p)));
    // The page of the larger text that holds this offset starts at or before it, and the next one after it.
    const uint32_t at = small.pageStart(p);
    const size_t q = large.pageOf(at);
    TEST_ASSERT_TRUE(large.pageStart(q) <= at);
    if (q + 1 < large.pageCount()) TEST_ASSERT_TRUE(large.pageStart(q + 1) > at);
  }
  TEST_ASSERT_EQUAL_size_t(0, small.pageOf(0));
  TEST_ASSERT_EQUAL_size_t(small.pageCount() - 1, small.pageOf((uint32_t)flow.size()));
}

void test_an_empty_flow_has_one_empty_page() {
  const std::string flow;
  Layout layout;
  layout.build(flow, style(228, 200), german());
  TEST_ASSERT_EQUAL_size_t(1, layout.pageCount());
  TEST_ASSERT_EQUAL_size_t(0, layout.lines().size());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_prose_is_justified_except_its_last_line);
  RUN_TEST(test_a_narrow_column_hyphenates_but_never_three_lines_in_a_row);
  RUN_TEST(test_a_word_longer_than_the_column_breaks_as_often_as_it_must);
  RUN_TEST(test_without_patterns_words_are_not_broken);
  RUN_TEST(test_soft_hyphens_win_over_the_patterns);
  RUN_TEST(test_an_existing_hyphen_is_a_break_without_a_new_one);
  RUN_TEST(test_verse_is_flush_left_unhyphenated_and_indented_when_it_goes_on);
  RUN_TEST(test_a_justified_line_never_stretches_its_spaces_more_than_three_times);
  RUN_TEST(test_a_word_is_broken_only_where_the_line_would_be_loose);
  RUN_TEST(test_a_tight_line_does_not_break_the_next_word_a_loose_one_does);
  RUN_TEST(test_verse_is_never_hyphenated_even_where_prose_would_be);
  RUN_TEST(test_layout_time_grows_linearly_with_the_text);
  RUN_TEST(test_words_deep_in_a_chain_of_no_break_spaces_are_still_hyphenated);
  RUN_TEST(test_the_next_space_is_looked_for_once_in_a_long_run);
  RUN_TEST(test_a_word_wider_than_the_column_is_cut);
  RUN_TEST(test_a_heading_is_never_left_alone_at_the_foot_of_a_page);
  RUN_TEST(test_pages_are_found_again_by_offset_after_a_size_change);
  RUN_TEST(test_an_empty_flow_has_one_empty_page);
  return UNITY_END();
}
