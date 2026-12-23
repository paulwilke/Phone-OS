// Hyphenation for the reader (allow-non-english: holds German, Czech and Slovak words as test data).
//
// Every expected break below was computed by the plain reference implementation of Liang's method in
// scripts/make_hyphenation.py over the same pattern files, not by the code under test:
//     python3 scripts/make_hyphenation.py --words de Geburtstagsgeschenk Schifffahrt ...
// prints one row per word in the form used here. The rows that show the minimum letters before and after a
// break name what the patterns alone would allow (the reference with both minimums set to 1).
// Words beyond ASCII are written with escapes: the generated and the tested code hold no such letters.

#include <unity.h>

#include <string>
#include <vector>

#include <apps/reader/Hyphenator.h>

using apps::reader::HyphenLanguage;
using apps::reader::hyphenate;
using apps::reader::hyphenLanguage;

void setUp() {}
void tearDown() {}

namespace {

struct Row {
  const char32_t* word;
  const char32_t* expected;  // the word with a '-' at every break
};

std::string utf8(const std::u32string& text) {
  std::string out;
  for (char32_t c : text) {
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

std::u32string shown(HyphenLanguage language, const std::u32string& word) {
  const std::vector<bool> breaks = hyphenate(language, word);
  TEST_ASSERT_EQUAL_UINT(word.size(), breaks.size());
  std::u32string out;
  for (size_t i = 0; i < word.size(); ++i) {
    out += word[i];
    if (breaks[i]) out += U'-';
  }
  return out;
}

void check(HyphenLanguage language, const std::u32string& word, const std::u32string& expected) {
  const std::string got = utf8(shown(language, word));
  TEST_ASSERT_EQUAL_STRING_MESSAGE(utf8(expected).c_str(), got.c_str(), utf8(word).c_str());
}

template <size_t N>
void checkAll(HyphenLanguage language, const Row (&rows)[N]) {
  for (const Row& row : rows) check(language, row.word, row.expected);
}

bool noBreak(HyphenLanguage language, const std::u32string& word) {
  for (bool b : hyphenate(language, word))
    if (b) return false;
  return true;
}

}  // namespace

void test_german_words() {
  const Row rows[] = {
      {U"Geburtstagsgeschenk", U"Ge-burts-tags-ge-schenk"},
      {U"Schifffahrt", U"Schiff-fahrt"},
      {U"Silbentrennung", U"Sil-ben-tren-nung"},
      {U"Donaudampfschifffahrtsgesellschaft", U"Do-nau-dampf-schiff-fahrts-ge-sell-schaft"},
      {U"Kindergarten", U"Kin-der-gar-ten"},
      {U"Hausaufgaben", U"Haus-auf-ga-ben"},
      {U"Erdbeermarmelade", U"Erd-beer-mar-me-la-de"},
      {U"Rechtschreibung", U"Recht-schrei-bung"},
      {U"Weihnachtsmann", U"Weih-nachts-mann"},
      {U"Eisenbahn", U"Ei-sen-bahn"},
      {U"Tabelle", U"Ta-bel-le"},
      {U"Stra\u00dfe", U"Stra-\u00dfe"},
      {U"Gr\u00f6\u00dfe", U"Gr\u00f6-\u00dfe"},
      {U"Fu\u00dfball", U"Fu\u00df-ball"},
      {U"Gr\u00fc\u00dfe", U"Gr\u00fc-\u00dfe"},
      {U"M\u00e4dchen", U"M\u00e4d-chen"},
      {U"H\u00e4user", U"H\u00e4u-ser"},
      {U"M\u00fcllabfuhr", U"M\u00fcll-ab-fuhr"},
      {U"B\u00fccherregal", U"B\u00fc-cher-re-gal"},
      {U"Schl\u00fcssel", U"Schl\u00fcs-sel"},
      {U"\u00c4hnlichkeit", U"\u00c4hn-lich-keit"},
      {U"\u00d6ffentlichkeit", U"\u00d6f-fent-lich-keit"},
      {U"\u00dcbungsheft", U"\u00dcbungs-heft"},
      {U"Caf\u00e9", U"Ca-f\u00e9"},
  };
  checkAll(HyphenLanguage::German, rows);
}

void test_czech_words() {
  // The single letters between two breaks (\u010de-\u0161-tina) are what Sojka's patterns allow: either break
  // is right, and the line breaker picks one.
  const Row rows[] = {
      {U"\u010de\u0161tina", U"\u010de-\u0161-tina"},
      {U"p\u0159\u00edli\u0161", U"p\u0159\u00ed-li\u0161"},
      {U"\u017elu\u0165ou\u010dk\u00fd", U"\u017elu-\u0165ou\u010dk\u00fd"},
      {U"\u010f\u00e1belsk\u00e9", U"\u010f\u00e1-bel-sk\u00e9"},
      {U"nejneobhospoda\u0159ov\u00e1vateln\u011bj\u0161\u00edmi",
       U"nej-neob-ho-s-po-da-\u0159o-v\u00e1-va-tel-n\u011bj-\u0161\u00edmi"},
      {U"st\u0159edo\u0161kolsk\u00fd", U"st\u0159e-do-\u0161kol-sk\u00fd"},
      {U"\u010ceskoslovensko", U"\u010ce-s-ko-slo-ven-sko"},
      {U"mluvnice", U"mluv-nice"},
      {U"po\u010d\u00edta\u010d", U"po-\u010d\u00ed-ta\u010d"},
      {U"kamar\u00e1d", U"ka-ma-r\u00e1d"},
      {U"nemocnice", U"ne-moc-nice"},
  };
  checkAll(HyphenLanguage::Czech, rows);
}

void test_slovak_words() {
  const Row rows[] = {
      {U"\u013e\u00fabi\u0165", U"\u013e\u00fa-bi\u0165"},
      {U"m\u00e4k\u010de\u0148", U"m\u00e4k-\u010de\u0148"},
      {U"\u010fakujem", U"\u010fa-ku-jem"},
      {U"\u013dubom\u00edr", U"\u013du-bo-m\u00edr"},
      {U"rozpr\u00e1vanie", U"roz-pr\u00e1-va-nie"},
      {U"\u0161tvrtok", U"\u0161tvr-tok"},
      {U"kvetin\u00e1\u010d", U"kve-ti-n\u00e1\u010d"},
  };
  checkAll(HyphenLanguage::Slovak, rows);
}

// Every capital the patterns' alphabets need, in a word that has a break: a capital the lower-casing missed
// would leave its word without any.
void test_upper_case_gives_the_breaks_of_lower_case() {
  const Row german[] = {
      {U"GEBURTSTAGSGESCHENK", U"GE-BURTS-TAGS-GE-SCHENK"},
      {U"\u00c4HNLICHKEIT", U"\u00c4HN-LICH-KEIT"},
      {U"\u00d6FFENTLICHKEIT", U"\u00d6F-FENT-LICH-KEIT"},
      {U"\u00dcBUNGSHEFT", U"\u00dcBUNGS-HEFT"},
      {U"STRA\u1e9eE", U"STRA-\u1e9eE"},  // the capital sharp s
  };
  const Row czech[] = {
      {U"\u0158E\u0160EN\u00cd", U"\u0158E-\u0160EN\u00cd"},
      {U"\u010cTVRTEK", U"\u010cTVR-TEK"},
      {U"\u010e\u00c1BELSK\u00dd", U"\u010e\u00c1-BEL-SK\u00dd"},
      {U"D\u011aDE\u010cEK", U"D\u011a-DE-\u010cEK"},
      {U"\u0164UKAT", U"\u0164U-KAT"},
      {U"\u017dIRAFA", U"\u017dI-RAFA"},
      {U"P\u00c9\u010cOVAT", U"P\u00c9-\u010cO-VAT"},
      {U"K\u00d3DOV\u00c1N\u00cd", U"K\u00d3-DO-V\u00c1N\u00cd"},
      {U"\u00daTER\u00ddKY", U"\u00daTE-R\u00ddKY"},
      {U"V\u00ddLET", U"V\u00dd-LET"},
      {U"D\u016eLE\u017dIT\u00dd", U"D\u016e-LE-\u017dIT\u00dd"},
      {U"DLA\u0147OV\u00dd", U"DLA-\u0147OV\u00dd"},
      {U"ST\u0139PEC", U"ST\u0139-PEC"},
  };
  const Row slovak[] = {
      {U"\u013dUBOVO\u013dN\u00dd", U"\u013dU-BO-VO\u013dN\u00dd"},
      {U"V\u0154TA\u010cKA", U"V\u0154-TA\u010cKA"},
      {U"P\u00d4SOBENIE", U"P\u00d4-SO-BE-NIE"},
      {U"M\u00c4K\u010cE\u0147", U"M\u00c4K-\u010cE\u0147"},
      {U"\u010cERVEN\u00dd", U"\u010cER-VEN\u00dd"},
      {U"\u017dELEZNICA", U"\u017dE-LEZ-NICA"},
      {U"\u010eAKUJEM", U"\u010eA-KU-JEM"},
      {U"\u0147UFA\u0164", U"\u0147U-FA\u0164"},
      {U"\u00daLOHAMI", U"\u00daLO-HAMI"},
      {U"V\u00ddCHOD", U"V\u00dd-CHOD"},
      {U"DIEV\u010cAT\u00c1", U"DIEV-\u010cAT\u00c1"},
  };
  checkAll(HyphenLanguage::German, german);
  checkAll(HyphenLanguage::Czech, czech);
  checkAll(HyphenLanguage::Slovak, slovak);
  // Mixed case is the same word.
  check(HyphenLanguage::German, U"gEBURTStagsGESCHENK", U"gE-BURTS-tags-GE-SCHENK");
}

void test_minimum_letters_before_and_after_a_break() {
  // German: 2 and 2. The patterns alone allow A-ben-d, O-ma, Ober as O-ber and \u00dcbun-g.
  check(HyphenLanguage::German, U"Abend", U"Abend");
  check(HyphenLanguage::German, U"Oma", U"Oma");
  check(HyphenLanguage::German, U"Ober", U"Ober");
  check(HyphenLanguage::German, U"\u00dcbung", U"\u00dcbung");
  // Czech: 2 and 3. The patterns allow u-\u010di-tel-ka, \u0161ko-la, d\u00ed-t\u011b, po-h\u00e1d-ka.
  check(HyphenLanguage::Czech, U"u\u010ditelka", U"u\u010di-telka");
  check(HyphenLanguage::Czech, U"\u0161kola", U"\u0161kola");
  check(HyphenLanguage::Czech, U"d\u00edt\u011b", U"d\u00edt\u011b");
  check(HyphenLanguage::Czech, U"poh\u00e1dka", U"po-h\u00e1dka");
  // Slovak: 2 and 3. The patterns allow diev-\u010da, spo-lu-pr\u00e1-ca.
  check(HyphenLanguage::Slovak, U"diev\u010da", U"diev\u010da");
  check(HyphenLanguage::Slovak, U"spolupr\u00e1ca", U"spo-lu-pr\u00e1ca");
  // Too short for any break at all.
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::German, U"ab"));
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::German, U"Abc"));
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::Czech, U"okno"));
}

// Patterns that hold the dot of the word's start or end. Without the ones at the start: aufessen is broken
// au-fes-sen, Urenkel loses Ur-, Abart its break, od\u00eds\u0165 its break and rozum gains ro-zum. Without
// the ones at the end, Staubecken (Stau-becken or Staub-ecken) is broken; the patterns leave it whole.
void test_patterns_at_the_start_and_the_end_of_a_word() {
  check(HyphenLanguage::German, U"aufessen", U"auf-es-sen");
  check(HyphenLanguage::German, U"Urenkel", U"Ur-en-kel");
  check(HyphenLanguage::German, U"Abart", U"Ab-art");
  check(HyphenLanguage::German, U"Staubecken", U"Staubecken");
  check(HyphenLanguage::Slovak, U"od\u00eds\u0165", U"od-\u00eds\u0165");
  check(HyphenLanguage::Slovak, U"rozum", U"rozum");
}

void test_slovak_exceptions_replace_the_patterns() {
  // The file's \hyphenation list: ne-do-stat-ka-mi, me-t\u00f3-da, sep-tem-bra, dos\u0165. The patterns alone
  // give ne-dos-tat-kami; the minimum of 3 after a break holds for an exception too.
  check(HyphenLanguage::Slovak, U"nedostatkami", U"ne-do-stat-kami");
  check(HyphenLanguage::Slovak, U"NEDOSTATKAMI", U"NE-DO-STAT-KAMI");
  check(HyphenLanguage::Slovak, U"met\u00f3da", U"me-t\u00f3da");
  check(HyphenLanguage::Slovak, U"septembra", U"sep-tem-bra");
  check(HyphenLanguage::Slovak, U"dos\u0165", U"dos\u0165");
  // A longer word that starts like an exception is not one.
  check(HyphenLanguage::Slovak, U"rozpr\u00e1vka", U"roz-pr\u00e1vka");
}

void test_a_character_outside_the_alphabet_gives_no_breaks() {
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::German, U"Geburtstags2geschenk"));
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::German, U"Geburtstags-geschenk"));
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::German, U"Geburtstags.geschenk"));  // the patterns' own word end
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::German, U"Sm\u00f8rrebr\u00f8d"));
  // The Slovak patterns have no q and no \u013a; the Czech ones have \u013a.
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::Slovak, U"kvetin\u00e1\u010dq"));
  TEST_ASSERT_TRUE(noBreak(HyphenLanguage::Slovak, U"st\u013apec"));
  check(HyphenLanguage::Czech, U"st\u013apec", U"st\u013a-pec");
}

void test_none_empty_and_short_words() {
  const std::vector<bool> none = hyphenate(HyphenLanguage::None, U"Geburtstagsgeschenk");
  TEST_ASSERT_EQUAL_UINT(19, none.size());
  for (bool b : none) TEST_ASSERT_FALSE(b);
  TEST_ASSERT_EQUAL_UINT(0, hyphenate(HyphenLanguage::German, U"").size());
  TEST_ASSERT_EQUAL_UINT(1, hyphenate(HyphenLanguage::Czech, U"a").size());
  TEST_ASSERT_FALSE(hyphenate(HyphenLanguage::Czech, U"a")[0]);
  // An unknown enum value is treated like None.
  TEST_ASSERT_TRUE(noBreak(static_cast<HyphenLanguage>(9), U"Geburtstagsgeschenk"));
}

void test_a_long_word_stays_in_bounds() {
  // 600 letters, far beyond any real word: every walk ends inside the tables and the result has its size.
  std::u32string word;
  for (int i = 0; i < 40; ++i) word += U"Silbentrennung";
  word += std::u32string(40, U'a');
  const std::vector<bool> breaks = hyphenate(HyphenLanguage::German, word);
  TEST_ASSERT_EQUAL_UINT(word.size(), breaks.size());
  TEST_ASSERT_TRUE(breaks[2]);  // Sil-
  TEST_ASSERT_FALSE(breaks[word.size() - 1]);
  TEST_ASSERT_FALSE(breaks[word.size() - 2]);
}

void test_language_from_a_tag() {
  TEST_ASSERT_EQUAL(HyphenLanguage::German, hyphenLanguage("de"));
  TEST_ASSERT_EQUAL(HyphenLanguage::German, hyphenLanguage("de-DE"));
  TEST_ASSERT_EQUAL(HyphenLanguage::German, hyphenLanguage("de-AT"));
  TEST_ASSERT_EQUAL(HyphenLanguage::German, hyphenLanguage("de-CH"));
  TEST_ASSERT_EQUAL(HyphenLanguage::German, hyphenLanguage("DE"));
  TEST_ASSERT_EQUAL(HyphenLanguage::German, hyphenLanguage("de_DE"));
  TEST_ASSERT_EQUAL(HyphenLanguage::German, hyphenLanguage("de-Latn-DE"));
  TEST_ASSERT_EQUAL(HyphenLanguage::Czech, hyphenLanguage("cs"));
  TEST_ASSERT_EQUAL(HyphenLanguage::Czech, hyphenLanguage("cs-CZ"));
  TEST_ASSERT_EQUAL(HyphenLanguage::Slovak, hyphenLanguage("sk"));
  TEST_ASSERT_EQUAL(HyphenLanguage::Slovak, hyphenLanguage("sk-SK"));
  TEST_ASSERT_EQUAL(HyphenLanguage::None, hyphenLanguage("en"));
  TEST_ASSERT_EQUAL(HyphenLanguage::None, hyphenLanguage("fr-DE"));
  TEST_ASSERT_EQUAL(HyphenLanguage::None, hyphenLanguage(""));
  TEST_ASSERT_EQUAL(HyphenLanguage::None, hyphenLanguage("d"));
  TEST_ASSERT_EQUAL(HyphenLanguage::None, hyphenLanguage("deu"));
  TEST_ASSERT_EQUAL(HyphenLanguage::None, hyphenLanguage("-de"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_german_words);
  RUN_TEST(test_czech_words);
  RUN_TEST(test_slovak_words);
  RUN_TEST(test_upper_case_gives_the_breaks_of_lower_case);
  RUN_TEST(test_minimum_letters_before_and_after_a_break);
  RUN_TEST(test_patterns_at_the_start_and_the_end_of_a_word);
  RUN_TEST(test_slovak_exceptions_replace_the_patterns);
  RUN_TEST(test_a_character_outside_the_alphabet_gives_no_breaks);
  RUN_TEST(test_none_empty_and_short_words);
  RUN_TEST(test_a_long_word_stays_in_bounds);
  RUN_TEST(test_language_from_a_tag);
  return UNITY_END();
}
