// The book reader's typesetting (D-83): justified lines, hyphenation where a line would be loose and never on more
// than two lines in a row, soft hyphens before the patterns, verse flush left, headings kept with their text,
// and pages found again by a byte offset.
// allow-non-english: the books under test are German.

#include <unity.h>

#include <algorithm>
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
  RUN_TEST(test_a_word_wider_than_the_column_is_cut);
  RUN_TEST(test_a_heading_is_never_left_alone_at_the_foot_of_a_page);
  RUN_TEST(test_pages_are_found_again_by_offset_after_a_size_change);
  RUN_TEST(test_an_empty_flow_has_one_empty_page);
  return UNITY_END();
}
