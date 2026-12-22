// The book reader's flow (D-83): XHTML and text files turned into paragraphs, headings and line breaks; the
// encoding and the line ends of text files found from a sample.
// allow-non-english: the books under test are German and Czech.

#include <unity.h>

#include <algorithm>

#include <string>
#include <vector>

#include <apps/reader/Flow.h>

using namespace apps::reader;

void setUp() {}
void tearDown() {}

namespace {
const std::string H(1, flow::kHeading);
const std::string BR(1, flow::kLineBreak);

std::string text(const std::string& t) { return flow::fromText(t, flow::textStyleOf(t)); }

// The XHTML fed in pieces of `piece` bytes, the paragraphs taken out as they come.
std::string inPieces(const std::string& x, size_t piece) {
  flow::XhtmlFlow f;
  std::string out;
  for (size_t at = 0; at < x.size(); at += piece) {
    f.feed(std::string_view(x).substr(at, piece));
    f.take(out);
  }
  out += f.finish();
  return out;
}

// Paragraphs broken at `columns` characters (not bytes), a blank line between them.
std::string hardWrapped(const std::vector<std::string>& paragraphs, size_t columns) {
  std::string out;
  for (const std::string& p : paragraphs) {
    std::string line;
    size_t chars = 0;
    size_t start = 0;
    while (start < p.size()) {
      size_t end = p.find(' ', start);
      if (end == std::string::npos) end = p.size();
      const std::string word = p.substr(start, end - start);
      size_t wordChars = 0;
      for (char c : word) wordChars += ((uint8_t)c & 0xC0) != 0x80;
      if (chars && chars + 1 + wordChars > columns) {
        out += line + "\n";
        line.clear();
        chars = 0;
      }
      if (chars) {
        line += ' ';
        ++chars;
      }
      line += word;
      chars += wordChars;
      start = end + 1;
    }
    out += line + "\n\n";
  }
  return out;
}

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

// A chapter read a piece at a time gives the same flow as the whole of it, wherever the pieces are cut: inside a
// character, an entity, a tag with a '>' in a quoted value, a comment, a CDATA section, a skipped <style>.
void test_xhtml_in_pieces_is_the_same_as_the_whole() {
  std::string x = "<?xml version=\"1.0\"?><!DOCTYPE html><html><head><title>T</title><style>p{}</style></head><body>";
  for (int i = 0; i < 40; ++i) {
    x += "<h2 class=\"a>b\">Kapitel " + std::to_string(i) + "</h2><p>Gr\xc3\xbc\xc3\x9f" "e &amp; &#x201E;Zitat&#8220; "
         "<!-- ein <p>Kommentar</p> --><b>fett</b> \xe2\x80\x93 <![CDATA[a < b]]> \xf0\x9f\x98\x80 &nbsp;Ende<br/>"
         "zweite Zeile</p><pre>vor\n  formatiert</pre><ul><li>eins</li><li>zwei</li></ul><hr/>";
  }
  x += "</body></html>";
  const std::string whole = flow::fromXhtml(x);
  TEST_ASSERT_TRUE(whole.find("Gr\xc3\xbc\xc3\x9f" "e & \xe2\x80\x9eZitat") != std::string::npos);
  TEST_ASSERT_TRUE(whole.find("a < b") != std::string::npos);
  TEST_ASSERT_TRUE(whole.find("Kommentar") == std::string::npos);
  TEST_ASSERT_TRUE(whole.find("p{}") == std::string::npos);
  for (size_t piece : {1, 2, 3, 5, 7, 16, 17, 64, 1000}) {
    const std::string pieces = inPieces(x, piece);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(whole.c_str(), pieces.c_str(), std::to_string(piece).c_str());
  }
  // A document that ends inside a tag or an entity: the same as the whole too.
  for (const std::string& cut : {std::string("<p>eins</p><p>zw&amp"), std::string("<p>eins</p><p a=\"x>"),
                                 std::string("<p>eins<!-- nie zu"), std::string("<p>eins</p>\xc3")}) {
    TEST_ASSERT_EQUAL_STRING(flow::fromXhtml(cut).c_str(), inPieces(cut, 1).c_str());
  }
}

// A tag, comment or section of more than 16 KB is left out whole, the same in pieces as at once, and what waits
// for the next piece stays below that and one piece: a picture with megabytes in its src, a comment never closed,
// a '<' with no '>' after it, a section of 20 KB. The text around them stays.
void test_xhtml_a_huge_tag_is_passed_over_without_keeping_it() {
  std::string data;
  while (data.size() < 3 * 1024 * 1024) data += "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJ";
  std::string prose;
  while (prose.size() < 40 * 1024) prose += "Es war einmal ein Holzhacker. ";
  struct Case {
    std::string x;
    const char* before;
    const char* after;   // nullptr: nothing of the rest is text
    bool proseKept;
  };
  const Case cases[] = {
      {"<body><p>Vorher.</p><p><img alt=\"Bild\" src=\"data:image/png;base64," + data + "\"/>Nachher.</p></body>", "Vorher.", "Nachher.", false},
      {"<body><p>Vorher.</p><!-- nie geschlossen " + prose + prose + "</body>", "Vorher.", nullptr, false},
      {"<body><p>Vorher.</p><p>a < b " + prose + "</p></body>", "Vorher.", nullptr, false},
      {"<body><p>Vorher.</p><![CDATA[" + prose.substr(0, 20 * 1024) + "]]><p>Nachher.</p></body>", "Vorher.", "Nachher.", false},
      // "->", "]]" and ']>' inside a long comment end nothing; only "-->" does
      {"<body><p>Vorher.</p><!-- " + prose.substr(0, 20 * 1024) + " a->b ]]> - > " + prose.substr(0, 2048) + " --><p>Nachher.</p></body>",
       "Vorher.", "Nachher.", false},
      // a long section that ends in "]]]>" ends there, and one with "] ]>" in it goes on
      {"<body><p>Vorher.</p><![CDATA[" + prose.substr(0, 20 * 1024) + " ] ]> " + prose.substr(0, 2048) + "]]]><p>Nachher.</p></body>",
       "Vorher.", "Nachher.", false},
      // a '>' inside a quoted value of a long tag ends nothing
      {"<body><p>Vorher.</p><p title=\"" + std::string(20 * 1024, 'x') + "> " + prose.substr(0, 2048) + "\">Nachher.</p></body>",
       "Vorher.", "Nachher.", false},
      {"<body><p>Vorher.</p><p title='" + std::string(20 * 1024, 'x') + "> " + prose.substr(0, 2048) + "'>Nachher.</p></body>",
       "Vorher.", "Nachher.", false},
      {"<body><p>Vorher.</p><!-- kurz --><p>" + prose.substr(0, 16 * 1024) + "</p><p>Nachher.</p></body>", "Vorher.", "Nachher.", true},
  };
  for (const Case& c : cases) {
    const std::string whole = flow::fromXhtml(c.x);
    TEST_ASSERT_TRUE(whole.find(c.before) != std::string::npos);
    if (c.after) TEST_ASSERT_TRUE_MESSAGE(whole.find(c.after) != std::string::npos, c.x.substr(0, 60).c_str());
    TEST_ASSERT_EQUAL(c.proseKept, whole.find("Holzhacker") != std::string::npos);
    for (size_t piece : {(size_t)1000, (size_t)16384, (size_t)70000}) {
      flow::XhtmlFlow f;
      std::string out;
      size_t most = 0;
      for (size_t at = 0; at < c.x.size(); at += piece) {
        f.feed(std::string_view(c.x).substr(at, piece));
        f.take(out);
        most = std::max(most, f.held());
      }
      out += f.finish();
      TEST_ASSERT_EQUAL_STRING_MESSAGE(whole.c_str(), out.c_str(), std::to_string(piece).c_str());
      TEST_ASSERT_TRUE_MESSAGE(most <= flow::XhtmlFlow::kMaxTag + piece, std::to_string(most).c_str());
    }
  }
  // A tag of 16 KB is still waited for whole, one byte more is passed over: the counter-check of the bound's size.
  const std::string open = "<h1 title=\"";   // a heading: a tag that changes the flow
  const std::string fits = open + std::string(flow::XhtmlFlow::kMaxTag - open.size(), 'x');
  for (size_t extra : {(size_t)0, (size_t)1}) {
    flow::XhtmlFlow f;
    f.feed("<body>" + fits + std::string(extra, 'x'));
    TEST_ASSERT_EQUAL_size_t(extra ? 0 : flow::XhtmlFlow::kMaxTag, f.held());
    f.feed("\">Da</h1></body>");
    TEST_ASSERT_TRUE(f.finish()[0] == '\x01');   // a heading either way
  }
  // What a long tag does stays: it is read as the same tag with a short value. A part left out (<svg>, <script>)
  // is left out, and one that closes itself ("/>") leaves out nothing; a heading is one, a paragraph ends.
  const std::string value(20 * 1024, 'x');
  const std::string forms[] = {
      "<body><p>Vorher.</p><svg data-x=\"@@\"><text>Bildtext</text></svg><p>Nachher.</p></body>",
      "<body><p>Vorher.</p><script src='@@'/><p>Nachher.</p></body>",
      "<body><p>Vorher.</p><script src='@@' /><p>Nachher.</p></body>",
      "<body><p>Vorher.</p><img alt=\"@@/\">Nachher.</p></body>",   // a '/' in quotes closes nothing
      "<body><p>Vorher.</p><svg data-x=/\"@@\"><text>Bildtext</text></svg><p>Nachher.</p></body>",
      "<body><h2 class=\"@@\">Titel</h2><p>Text.</p></body>",
      "<body><p>Eins.<p class=\"@@\">Zwei.</p></body>",
      "<body><p>Eins.</p ><epub:switch title=\"@@\"><p>Zwei.</p></epub:switch></body>",
      "<body><head><title>T</title></head @@><p>Text.</p></body>",
  };
  for (const std::string& form : forms) {
    const size_t at = form.find("@@");
    const std::string shortTag = form.substr(0, at) + "k" + form.substr(at + 2);
    const std::string longTag = form.substr(0, at) + value + form.substr(at + 2);
    const std::string expected = flow::fromXhtml(shortTag);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(expected.c_str(), flow::fromXhtml(longTag).c_str(), form.c_str());
    flow::XhtmlFlow f;
    std::string out;
    for (size_t i = 0; i < longTag.size(); i += 1000) {
      f.feed(std::string_view(longTag).substr(i, 1000));
      f.take(out);
    }
    out += f.finish();
    TEST_ASSERT_EQUAL_STRING_MESSAGE(expected.c_str(), out.c_str(), form.c_str());
  }
  TEST_ASSERT_TRUE(flow::fromXhtml(std::string(forms[0]).replace(forms[0].find("@@"), 2, value)).find("Bildtext") == std::string::npos);
}

// A copy of a flow made while it passes over a long tag goes on passing over it, as the flow itself does.
void test_xhtml_a_copy_made_inside_a_long_tag_goes_on_the_same() {
  const std::string x = "<body><p>Vorher.</p><h2 data-x=\"" + std::string(40 * 1024, 'x') + "\">Titel</h2><p>Nachher.</p></body>";
  const std::string whole = flow::fromXhtml(x);
  flow::XhtmlFlow f;
  std::string first;
  f.feed(std::string_view(x).substr(0, 30 * 1024));
  f.take(first);
  TEST_ASSERT_TRUE(f.held() < 1024);   // passing over it
  flow::XhtmlFlow copy;
  copy = f;
  for (flow::XhtmlFlow* g : {&f, &copy}) {
    std::string out = first;
    g->feed(std::string_view(x).substr(30 * 1024));
    out += g->finish();
    TEST_ASSERT_EQUAL_STRING(whole.c_str(), out.c_str());
  }
}

// A chapter that is one paragraph (a converter that wrote no <p>) comes in paragraphs of at most 64 KB, ended at
// a space; one without any space at twice that. Nothing is lost on the way.
void test_xhtml_a_huge_paragraph_is_parted() {
  std::string words;
  while (words.size() < 300 * 1024) words += "Holzhacker und Walde ";
  const std::string flow = flow::fromXhtml("<body>" + words + "</body>");
  size_t longest = 0, start = 0, paragraphs = 0;
  for (size_t end; (end = flow.find('\n', start)) != std::string::npos; start = end + 1, ++paragraphs)
    longest = std::max(longest, end - start);
  TEST_ASSERT_TRUE(paragraphs >= 4);
  TEST_ASSERT_TRUE(longest <= 64 * 1024 + 16);
  std::string joined = flow;
  std::replace(joined.begin(), joined.end(), '\n', ' ');
  words.pop_back();
  joined.pop_back();
  TEST_ASSERT_TRUE(joined == words);
  // Without a space.
  std::string run;
  while (run.size() < 300 * 1024) run += "Holzhacker";
  const std::string runFlow = flow::fromXhtml("<p>" + run + "</p>");
  start = 0;
  longest = 0;
  for (size_t end; (end = runFlow.find('\n', start)) != std::string::npos; start = end + 1)
    longest = std::max(longest, end - start);
  TEST_ASSERT_EQUAL_size_t(128 * 1024, longest);
  std::string runJoined = runFlow;
  runJoined.erase(std::remove(runJoined.begin(), runJoined.end(), '\n'), runJoined.end());
  TEST_ASSERT_TRUE(runJoined == run);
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

// A text saved from a word processor: one paragraph per line, longer than a line on the page, no blank lines. Each
// line is a paragraph of prose, not a verse; blank lines between such paragraphs add nothing, two add an empty one.
void test_text_with_a_paragraph_per_line_is_prose() {
  const std::string line =
      "Es war einmal ein armer Holzhacker, der wohnte mit seiner Frau und seinen zwei Kindern vor einem grossen "
      "Walde, und er hatte wenig zu beissen.";
  std::string file;
  for (int i = 0; i < 30; ++i) file += "Absatz " + std::to_string(i) + ": " + line + "\n";
  const flow::TextStyle style = flow::textStyleOf(file);
  TEST_ASSERT_TRUE(style.lineIsParagraph);
  TEST_ASSERT_FALSE(style.unwrap);
  const std::string flow = flow::fromText(file, style);
  TEST_ASSERT_TRUE(flow.find(BR) == std::string::npos);
  TEST_ASSERT_EQUAL_INT(30, (int)std::count(flow.begin(), flow.end(), '\n'));
  // The same with a blank line between the paragraphs, and two before the last.
  std::string spaced;
  for (int i = 0; i < 30; ++i) spaced += "Absatz " + std::to_string(i) + ": " + line + (i == 28 ? "\n\n\n" : "\n\n");
  const std::string spacedFlow = flow::fromText(spaced, flow::textStyleOf(spaced));
  TEST_ASSERT_TRUE(spacedFlow.find(BR) == std::string::npos);
  TEST_ASSERT_EQUAL_INT(31, (int)std::count(spacedFlow.begin(), spacedFlow.end(), '\n'));
  TEST_ASSERT_TRUE(spacedFlow.find("\n\nAbsatz 29") != std::string::npos);
  // A short heading line before them is a paragraph of its own; the poem below keeps its verses (the counter-check).
  const std::string headed = "Kapitel eins\n" + file;
  TEST_ASSERT_EQUAL_INT(0, (int)flow::fromText(headed, flow::textStyleOf(headed)).rfind("Kapitel eins\nAbsatz 0", 0));
}

// Prose broken at a fixed width with a blank line between its paragraphs is joined into those paragraphs, also
// where the width in bytes is larger than a line of a page: Czech broken at 78 characters (about 90 bytes) and
// German broken at 100. Lengths count characters, and blank lines between paragraphs of several lines mean the
// lines are not paragraphs.
void test_text_hard_wrapped_at_any_usual_width_in_any_language_is_joined() {
  const std::string czech =
      "Byl jednou jeden chudý dřevorubec, který bydlel se svou ženou a dvěma dětmi na kraji velikého lesa. "
      "Chlapec se jmenoval Jeníček a děvčátko Mařenka. Neměl skoro co do úst a jednou, když přišla do země "
      "veliká drahota, nemohl už sehnat ani každodenní chléb. Když tak večer v posteli přemýšlel a převaloval "
      "se starostmi, povzdechl si a řekl své ženě, že neví, čím uživí své ubohé děti, když sami nemají nic.";
  const std::string german =
      "Es war einmal ein armer Holzhacker, der wohnte mit seiner Frau und seinen zwei Kindern vor einem grossen "
      "Walde. Das Knaebchen hiess Haensel und das Maedchen Gretel. Er hatte wenig zu beissen und zu brechen, und "
      "einmal, als grosse Teuerung ins Land kam, konnte er auch das taegliche Brot nicht mehr schaffen. Wie er sich "
      "nun abends im Bette Gedanken machte und sich vor Sorgen herumwaelzte, seufzte er und sprach zu seiner Frau.";
  struct Case { const std::string* text; size_t columns; };
  for (const Case& c : {Case{&czech, 76}, Case{&czech, 78}, Case{&german, 100}, Case{&german, 72}}) {
    std::vector<std::string> paragraphs;
    for (int i = 0; i < 15; ++i) paragraphs.push_back(std::to_string(i) + ". " + *c.text + " " + *c.text);
    const std::string file = hardWrapped(paragraphs, c.columns);
    const flow::TextStyle style = flow::textStyleOf(file);
    const std::string what = std::to_string(c.columns);
    TEST_ASSERT_TRUE_MESSAGE(style.unwrap, what.c_str());
    TEST_ASSERT_FALSE_MESSAGE(style.lineIsParagraph, what.c_str());
    const std::string flow = flow::fromText(file, style);
    TEST_ASSERT_EQUAL_INT_MESSAGE(15, (int)std::count(flow.begin(), flow.end(), '\n'), what.c_str());
    TEST_ASSERT_TRUE(flow.find(BR) == std::string::npos);
  }
  // Czech broken at 78 characters with no blank lines (paragraphs only indented): its lines are about 90 bytes,
  // longer than a line on the page in bytes but not in characters, and stay lines, not one paragraph each.
  std::string all;
  for (int i = 0; i < 15; ++i) all += std::to_string(i) + ". " + czech + " " + czech + " ";
  all.pop_back();
  std::string indented = hardWrapped({all}, 78);
  indented.pop_back();   // no blank line at all
  const flow::TextStyle indentedStyle = flow::textStyleOf(indented);
  TEST_ASSERT_FALSE(indentedStyle.unwrap);
  TEST_ASSERT_FALSE(indentedStyle.lineIsParagraph);
  // Broken wider than prose is broken: still its paragraphs, not a paragraph per line.
  std::vector<std::string> paragraphs;
  for (int i = 0; i < 15; ++i) paragraphs.push_back(std::to_string(i) + ". " + german + " " + german);
  const std::string wide = hardWrapped(paragraphs, 130);
  TEST_ASSERT_FALSE(flow::textStyleOf(wide).lineIsParagraph);
  const std::string wideFlow = text(wide);
  TEST_ASSERT_EQUAL_INT(15, (int)std::count(wideFlow.begin(), wideFlow.end(), '\n'));
}

namespace {

std::string utf16(const std::u16string& s, bool bigEndian, bool bom = true) {
  std::string out;
  auto put = [&](char16_t u) {
    const char hi = (char)(u >> 8), lo = (char)(u & 0xFF);
    out += bigEndian ? hi : lo;
    out += bigEndian ? lo : hi;
  };
  if (bom) put(0xFEFF);
  for (char16_t u : s) put(u);
  return out;
}

}  // namespace

// UTF-16 with a byte order mark (Notepad's "Unicode") in both byte orders, a character outside the first plane
// among them; the byte order mark is not text. Without the mark the bytes are not taken for UTF-16 (the
// counter-check).
void test_text_in_utf16_with_a_byte_order_mark() {
  const std::u16string words = u"\u0160\u0165astn\u00fd \u010dlov\u011bk\nM\u00e4rchen \U0001D11E\n";
  const std::string expected = "\xc5\xa0\xc5\xa5" "astn\xc3\xbd \xc4\x8dlov\xc4\x9bk" + BR + "M\xc3\xa4rchen \xf0\x9d\x84\x9e\n";
  for (bool big : {false, true}) {
    const std::string bytes = utf16(words, big);
    const flow::TextStyle style = flow::textStyleOf(bytes);
    TEST_ASSERT_TRUE(style.utf16 == (big ? flow::TextStyle::Utf16::BigEndian : flow::TextStyle::Utf16::LittleEndian));
    TEST_ASSERT_FALSE(style.windows1252);
    TEST_ASSERT_EQUAL_STRING(expected.c_str(), flow::fromText(bytes, style).c_str());
  }
  TEST_ASSERT_TRUE(flow::textStyleOf(utf16(words, false, false)).utf16 == flow::TextStyle::Utf16::No);
  // A lone surrogate is the replacement character, an odd last byte is dropped.
  TEST_ASSERT_EQUAL_STRING("a\xef\xbf\xbd" "b", flow::utf8FromUtf16(utf16(u"a\xd800" "b", false) + "x", false).c_str());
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
  RUN_TEST(test_xhtml_in_pieces_is_the_same_as_the_whole);
  RUN_TEST(test_xhtml_a_huge_paragraph_is_parted);
  RUN_TEST(test_xhtml_a_huge_tag_is_passed_over_without_keeping_it);
  RUN_TEST(test_xhtml_a_copy_made_inside_a_long_tag_goes_on_the_same);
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
  RUN_TEST(test_text_with_a_paragraph_per_line_is_prose);
  RUN_TEST(test_text_hard_wrapped_at_any_usual_width_in_any_language_is_joined);
  RUN_TEST(test_text_in_utf16_with_a_byte_order_mark);
  RUN_TEST(test_utf8_validation);
  return UNITY_END();
}
