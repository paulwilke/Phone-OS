// The book reader's flow (D-83): XHTML and text files turned into paragraphs, headings and line breaks; the
// encoding and the line ends of text files found from a sample.
// allow-non-english: the books under test are German.

#include <unity.h>

#include <string>

#include <apps/reader/Flow.h>

using namespace apps::reader;

void setUp() {}
void tearDown() {}

namespace {
const std::string H(1, flow::kHeading);
const std::string BR(1, flow::kLineBreak);

std::string text(const std::string& t) { return flow::fromText(t, flow::textStyleOf(t)); }
}  // namespace

// ---- XHTML -----------------------------------------------------------------------------------------------

void test_xhtml_paragraphs_headings_and_breaks() {
  TEST_ASSERT_EQUAL_STRING((H + "Titel\nErster Absatz.\nVers eins" + BR + "Vers zwei\n").c_str(),
                           flow::fromXhtml("<h1>Titel</h1><p>Erster   Absatz.</p><p>Vers eins<br/>Vers zwei</p>").c_str());
}

void test_xhtml_white_space_joins_across_tags() {
  // The space before "c" comes after a closing tag and a line end: it must stay one space.
  TEST_ASSERT_EQUAL_STRING("a b c\n", flow::fromXhtml("<p>a <b>b</b>\n c</p>").c_str());
  TEST_ASSERT_EQUAL_STRING("ab\n", flow::fromXhtml("<p>a<i>b</i></p>").c_str());   // and none where there is none
}

void test_xhtml_leaves_out_what_is_not_text() {
  const std::string flow = flow::fromXhtml(
      "<html><head><title>Kopf</title><style>p{color:red}</style></head><body><script>var x = 1;</script>"
      "<p>Text</p><svg><text>Bild</text></svg></body></html>");
  TEST_ASSERT_EQUAL_STRING("Text\n", flow.c_str());
}

void test_xhtml_entities_lists_rules_and_preformatted_text() {
  TEST_ASSERT_EQUAL_STRING("\xc3\xa4 & \xe2\x80\x9e\x78\xe2\x80\x9c\n", flow::fromXhtml("<p>&auml; &amp; &#x201E;x&#8220;</p>").c_str());
  TEST_ASSERT_EQUAL_STRING("\xe2\x80\x93 eins\n\xe2\x80\x93 zwei\n", flow::fromXhtml("<ul><li>eins</li><li>zwei</li></ul>").c_str());
  TEST_ASSERT_EQUAL_STRING("a\n\nb\n", flow::fromXhtml("<p>a</p><hr/><p>b</p>").c_str());
  TEST_ASSERT_EQUAL_STRING(("x" + BR + "y\n").c_str(), flow::fromXhtml("<pre>x\ny</pre>").c_str());
}

void test_xhtml_keeps_soft_hyphens_and_maps_look_alikes() {
  // U+00AD stays for the layout; U+2011 (a non-breaking hyphen the fonts lack) becomes '-'; zero-width spaces go.
  TEST_ASSERT_EQUAL_STRING("Ur\xc2\xadgro\xc3\x9f\x76\x61ter E-Mail ab\n",
                           flow::fromXhtml("<p>Ur&shy;gro&szlig;vater E&#x2011;Mail a&#x200B;b</p>").c_str());
}

void test_xhtml_survives_broken_markup() {
  // Unclosed tags, a stray '<', a cut-off end: text comes out, nothing hangs.
  const std::string flow = flow::fromXhtml("<p>eins <b>zwei<p>drei < vier <i");
  TEST_ASSERT_TRUE(flow.find("eins zwei") != std::string::npos);
  TEST_ASSERT_TRUE(flow.find("drei") != std::string::npos);
}

// ---- text files ------------------------------------------------------------------------------------------

void test_text_lines_are_kept_and_blank_lines_end_paragraphs() {
  TEST_ASSERT_EQUAL_STRING(("Titel\nErster Absatz" + BR + "zweite Zeile\n\nNach zwei\n").c_str(),
                           text("Titel\n\nErster Absatz\nzweite Zeile\n\n\nNach zwei\n").c_str());
}

void test_text_hard_wrapped_prose_is_joined() {
  std::string wrapped;
  for (int i = 0; i < 30; ++i)
    wrapped += (i % 6 == 5) ? "\n" : "Dies ist eine Zeile eines Textes, der fest umbrochen ist, Nummer " + std::to_string(i) + ".\n";
  const flow::TextStyle style = flow::textStyleOf(wrapped);
  TEST_ASSERT_TRUE(style.unwrap);
  const std::string flow = flow::fromText(wrapped, style);
  TEST_ASSERT_TRUE(flow.find("Nummer 0. Dies ist") != std::string::npos);   // a line end became a space
  TEST_ASSERT_TRUE(flow.find(BR) == std::string::npos);
  TEST_ASSERT_TRUE(flow.find("Nummer 4.\nDies") != std::string::npos);      // a blank line ended the paragraph
}

void test_text_a_poem_is_not_joined() {
  // Short lines: verses, not a hard-wrapped paragraph (the counter-check of the one above).
  std::string poem;
  for (int i = 0; i < 30; ++i) poem += (i % 5 == 4) ? "\n" : "Wer reitet so spaet durch Nacht und Wind?\n";
  TEST_ASSERT_FALSE(flow::textStyleOf(poem).unwrap);
  TEST_ASSERT_TRUE(flow::fromText(poem, flow::textStyleOf(poem)).find(BR) != std::string::npos);
}

void test_text_windows_1252_and_crlf() {
  const std::string cp = "Gr\xfc\xdf" "e \x84Hallo\x93 \x80\r\nZeile\r\n";
  const flow::TextStyle style = flow::textStyleOf(cp);
  TEST_ASSERT_TRUE(style.windows1252);
  TEST_ASSERT_EQUAL_STRING(("Gr\xc3\xbc\xc3\x9f" "e \xe2\x80\x9eHallo\xe2\x80\x9c \xe2\x82\xac" + BR + "Zeile\n").c_str(),
                           flow::fromText(cp, style).c_str());
  // UTF-8 with the same letters is read as UTF-8: the counter-check.
  const std::string utf8 = "Gr\xc3\xbc\xc3\x9f" "e\n";
  TEST_ASSERT_FALSE(flow::textStyleOf(utf8).windows1252);
  TEST_ASSERT_EQUAL_STRING(utf8.c_str(), text(utf8).c_str());
}

void test_text_a_line_of_spaces_is_a_blank_line() {
  TEST_ASSERT_EQUAL_STRING("eins\nzwei\n", text("eins\n   \nzwei\n").c_str());
}

void test_utf8_validation() {
  TEST_ASSERT_TRUE(flow::validUtf8("a\xc3\xa4\xe2\x80\x9e", false));
  TEST_ASSERT_FALSE(flow::validUtf8("a\xc3", false));
  TEST_ASSERT_TRUE(flow::validUtf8("a\xc3", true));    // a sample may end inside a character
  TEST_ASSERT_FALSE(flow::validUtf8("\xc0\xaf", false));   // overlong
  TEST_ASSERT_FALSE(flow::validUtf8("\xfc", false));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_xhtml_paragraphs_headings_and_breaks);
  RUN_TEST(test_xhtml_white_space_joins_across_tags);
  RUN_TEST(test_xhtml_leaves_out_what_is_not_text);
  RUN_TEST(test_xhtml_entities_lists_rules_and_preformatted_text);
  RUN_TEST(test_xhtml_keeps_soft_hyphens_and_maps_look_alikes);
  RUN_TEST(test_xhtml_survives_broken_markup);
  RUN_TEST(test_text_lines_are_kept_and_blank_lines_end_paragraphs);
  RUN_TEST(test_text_hard_wrapped_prose_is_joined);
  RUN_TEST(test_text_a_poem_is_not_joined);
  RUN_TEST(test_text_windows_1252_and_crlf);
  RUN_TEST(test_text_a_line_of_spaces_is_a_blank_line);
  RUN_TEST(test_utf8_validation);
  return UNITY_END();
}
