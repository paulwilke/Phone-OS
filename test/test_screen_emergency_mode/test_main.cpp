// Host tests for the page of the emergency mode (D-96): the word that switches it on, the switches while it is on,
// the two presses that end it, touch, and the layout in every language.
// allow-non-english: the catalogs under test contain German, French, Czech and Slovak.

#include <unity.h>

#include <DeviceRig.h>
#include <Shows.h>
#include <ui/Fonts.h>
#include <ui/Text.h>
#include <ui/screens/EmergencyModeScreen.h>

using namespace ui;

void setUp() {}
void tearDown() {}

namespace {

const Rect kContent = ScreenLayout::standard().content;

struct Page {
  DeviceRig rig;
  EmergencyModeScreen screen;
  explicit Page(const std::string& language = "en", Profile profile = ProfileBuilder().childName("Alex").build())
      : rig(std::move(profile)), screen(rig.context()) {
    rig.language(language);
    rig.poll();
    screen.onEnter();
    draw();
  }
  void draw() { screen.render(rig.frame); }
  void type(const std::string& keys) {
    for (char c : keys) screen.handle(Input::text(static_cast<uint32_t>(c)));
    draw();
  }
  void key(Key k, int times = 1) {
    for (int i = 0; i < times; ++i) screen.handle(Input::pressed(k));
    draw();
  }
  void switchOn() {
    type(rig.translator.get("emergency-mode.word"));
    key(Key::Select);
    TEST_ASSERT_TRUE(mode().on);
  }
  AppCore::State::EmergencyModeState mode() { return rig.core.state().emergencyMode; }
  bool says(const std::string& words) const {
    for (FontSize size : {FontSize::Small, FontSize::Text})
      for (bool onBlack : {false, true})
        if (shows::text(rig.frame, words, size, kContent, onBlack)) return true;
    return false;
  }
  bool saysWrapped(const std::string& words) const {
    for (std::string_view line : text::wrap(font(FontSize::Small), words, kContent.w - 12))
      if (!says(std::string(line))) return false;
    return true;
  }
};

}  // namespace

// ---- switching it on -----------------------------------------------------------------------------------------------

void test_the_page_says_what_the_mode_does_and_which_word_to_type() {
  Page page;
  TEST_ASSERT_TRUE(page.saysWrapped(page.rig.translator.get("emergency-mode.about")));
  TEST_ASSERT_TRUE(page.says("To switch it on, type this word:"));
  TEST_ASSERT_TRUE(page.says("emergency"));
  TEST_ASSERT_TRUE(page.says("_"));
}

void test_only_the_whole_word_switches_it_on() {
  for (const char* wrong : {"", "emergenc", "emergencyy", "notfallmodus", "sos"}) {
    Page page;
    page.type(wrong);
    TEST_ASSERT_TRUE_MESSAGE(page.screen.softKeys().action.empty(), wrong);
    page.key(Key::Select);
    TEST_ASSERT_FALSE_MESSAGE(page.mode().on, wrong);
  }
  Page page;
  page.type("emergency");
  TEST_ASSERT_FALSE(page.mode().on);                       // typed is not switched on yet
  TEST_ASSERT_EQUAL_STRING("Switch on", page.screen.softKeys().action.c_str());
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.mode().on);
  TEST_ASSERT_TRUE(page.says("Emergency mode is on"));
  TEST_ASSERT_TRUE(page.rig.nav.calls.empty());            // the switches are there at once
}

void test_capitals_count_like_small_letters_and_other_keys_are_not_taken() {
  Page page;
  page.type("EmeR1g. eN-cY");
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.mode().on);
}

void test_the_word_can_be_typed_on_the_keyboard_in_every_language() {
  languages::forEach([](const std::string& language, i18n::Translator& t) {
    if (language == i18n::kPseudoCode) return;             // letters nobody has a key for, on purpose
    const std::string word = t.get("emergency-mode.word");
    TEST_ASSERT_TRUE_MESSAGE(word.size() >= 5 && word.size() <= EmergencyModeScreen::kMaxLetters, language.c_str());
    for (char c : word) TEST_ASSERT_TRUE_MESSAGE(c >= 'a' && c <= 'z', (language + " " + word).c_str());
    TEST_ASSERT_TRUE(word != "sos");
    Page page(language);
    TEST_ASSERT_TRUE_MESSAGE(page.says(word), (language + " " + word).c_str());
    page.switchOn();
  });
}

// A catalog on the card may bring a word the field does not take: nobody could switch the mode on in that language.
void test_a_word_that_cannot_be_typed_is_replaced_by_the_english_one() {
  for (const char* word : {"\xC3\xBA" "raz", "two words", "abcdefghijklmnopq", ""}) {
    const std::string catalog = std::string("[meta]\ncode = \"xx\"\nname = \"Test\"\nnative = \"Test\"\nplural = \"one-other\"\n\n[strings]\nemergency-mode.word = \"") + word + "\"\n";
    Page page;
    std::vector<std::string> errors;
    const bool added = page.rig.translator.addUser(catalog.data(), catalog.size(), &errors);
    TEST_ASSERT_TRUE_MESSAGE(added, errors.empty() ? word : errors[0].c_str());
    page.rig.language("xx");
    page.draw();
    TEST_ASSERT_TRUE_MESSAGE(page.says("emergency"), word);
    page.type("emergency");
    page.key(Key::Select);
    TEST_ASSERT_TRUE_MESSAGE(page.mode().on, word);
  }
}

void test_back_deletes_and_with_an_empty_field_goes_back() {
  Page page;
  page.type("emx");
  TEST_ASSERT_EQUAL_STRING(page.rig.translator.get("key.delete").c_str(), page.screen.softKeys().back.c_str());
  page.key(Key::Back);
  page.type("ergency");
  TEST_ASSERT_FALSE(page.screen.softKeys().action.empty());
  page.key(Key::Back, 9);
  TEST_ASSERT_TRUE(page.rig.nav.calls.empty());
  page.key(Key::Back);
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
  TEST_ASSERT_FALSE(page.mode().on);
}

void test_what_was_typed_is_gone_when_the_page_is_opened_again() {
  Page page;
  page.type("emergency");
  page.screen.onLeave();
  page.screen.onEnter();
  page.draw();
  page.key(Key::Select);
  TEST_ASSERT_FALSE(page.mode().on);
}

// ---- the switches --------------------------------------------------------------------------------------------------

void test_the_rows_show_the_state_and_switch() {
  Page page;
  page.switchOn();
  TEST_ASSERT_TRUE(page.says("Radio"));
  TEST_ASSERT_TRUE(page.says("connected"));                // the mobile network
  TEST_ASSERT_TRUE(page.says("Search every 30 min"));

  page.key(Key::Select);                                   // the radio is first
  TEST_ASSERT_TRUE(page.mode().radio);
  TEST_ASSERT_TRUE(page.rig.core.takeRadioStartRequest());
  page.rig.radio.setUp(true);
  page.rig.core.setRadio(&page.rig.radio);
  page.key(Key::Select);
  TEST_ASSERT_FALSE(page.mode().radio);
  TEST_ASSERT_TRUE(page.rig.core.takeRadioStopRequest());

  page.key(Key::Down);                                     // the mobile network
  page.key(Key::Select);
  TEST_ASSERT_FALSE(page.rig.core.state().cellularEnabled);
  page.rig.modem.setNetwork("", 0);
  page.key(Key::Select);
  page.rig.poll();
  page.draw();
  TEST_ASSERT_TRUE(page.rig.core.state().cellularEnabled);
  TEST_ASSERT_TRUE(page.says("searching ..."));

  page.key(Key::Down);                                     // the automatic search
  page.key(Key::Select);
  TEST_ASSERT_FALSE(page.mode().search);
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.mode().search);

  page.key(Key::Down);                                     // the receiver
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.mode().gps);
}

// The radio of an SOS is ended with "End SOS" (D-62): the row says that it runs and leads there.
void test_the_radio_of_an_sos_is_ended_on_the_sos_page() {
  Page page("en", ProfileBuilder().childName("Alex").radio(true).build());
  page.rig.modem.setNetwork("", 0);
  page.rig.poll();
  page.switchOn();
  TEST_ASSERT_TRUE(page.rig.core.beginSos());
  TEST_ASSERT_TRUE(page.rig.core.chooseSos(SosPing::Kind::Emergency));
  TEST_ASSERT_TRUE(page.rig.core.state().emergencyRadio);
  page.draw();
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.rig.nav.opened(screen::kSos));
  TEST_ASSERT_TRUE(page.rig.core.state().emergencyRadio);
  TEST_ASSERT_FALSE(page.mode().radio);
}

void test_a_radio_that_did_not_start_is_said_in_its_row() {
  Page page;
  page.switchOn();
  page.key(Key::Select);
  page.rig.core.takeRadioStartRequest();
  page.rig.core.radioStartFailed();
  page.draw();
  TEST_ASSERT_TRUE(page.says("does not start"));
  page.rig.radio.setUp(true);                              // an SOS started it since
  page.rig.core.setRadio(&page.rig.radio);
  page.draw();
  TEST_ASSERT_FALSE(page.says("does not start"));
}

void test_ending_takes_two_presses_on_its_row() {
  Page page;
  page.switchOn();
  page.key(Key::Down, 4);
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.mode().on);                        // the first press only arms it
  page.key(Key::Up);
  page.key(Key::Down);
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.mode().on);                        // the focus was away: that was a first press again
  page.key(Key::Select);
  TEST_ASSERT_FALSE(page.mode().on);
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
}

void test_the_page_opens_on_the_switches_while_the_mode_is_on_and_back_leaves_it_on() {
  Page page;
  page.switchOn();
  page.key(Key::Down, 4);
  page.key(Key::Select);
  page.key(Key::Back);
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
  page.screen.onLeave();
  page.screen.onEnter();
  page.draw();
  TEST_ASSERT_TRUE(page.mode().on);
  TEST_ASSERT_TRUE(page.says("Emergency mode is on"));
  page.key(Key::Down, 4);
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.mode().on);                        // the press before leaving does not count
}

void test_a_tap_on_a_row_switches_it() {
  Page page;
  page.switchOn();
  const std::vector<TouchTarget> rows = page.screen.touchTargets();
  TEST_ASSERT_TRUE(rows.size() >= 5);
  size_t switched = 0;
  for (const TouchTarget& target : rows) {
    const Rect& r = target.rect;
    if (r.y < kContent.y || r.bottom() > kContent.bottom()) continue;   // the soft keys
    page.screen.handle(Input::touch(r.x + r.w / 2, r.y + r.h / 2));
    if (page.mode().gps) break;
    ++switched;
  }
  TEST_ASSERT_TRUE(page.mode().gps);
  TEST_ASSERT_EQUAL(3, switched);                          // radio, mobile network, search, then the receiver
}

// ---- the layout ----------------------------------------------------------------------------------------------------

void test_both_faces_are_drawn_inside_the_screen_in_every_language() {
  languages::forEach([](const std::string& language, i18n::Translator&) {
    Page page(language);
    FrameBuffer form;
    page.screen.render(form);
    TEST_ASSERT_FALSE_MESSAGE(form.clipped(), (language + ":\n" + form.describeClips()).c_str());
    page.type("wwwwwwwwwwwwwwww");
    FrameBuffer full;
    page.screen.render(full);
    TEST_ASSERT_FALSE_MESSAGE(full.clipped(), (language + ":\n" + full.describeClips()).c_str());
    page.rig.core.startEmergencyMode();
    FrameBuffer rows;
    page.screen.render(rows);
    TEST_ASSERT_FALSE_MESSAGE(rows.clipped(), (language + ":\n" + rows.describeClips()).c_str());
  });
}

void test_the_explanation_and_the_field_fit_on_the_page_in_the_shipped_languages() {
  languages::forEach([](const std::string& language, i18n::Translator& t) {
    if (language == i18n::kPseudoCode) return;
    Page page(language);
    TEST_ASSERT_TRUE_MESSAGE(page.saysWrapped(t.get("emergency-mode.about")), language.c_str());
    TEST_ASSERT_TRUE_MESSAGE(page.saysWrapped(t.get("emergency-mode.type")), language.c_str());
    // The field ends above the soft keys.
    TEST_ASSERT_EQUAL_MESSAGE(0, page.rig.frame.blackPixels(Rect{kContent.x, kContent.bottom() - 3, kContent.w, 3}), language.c_str());
    page.type("zz");
    TEST_ASSERT_TRUE_MESSAGE(page.says("zz_"), language.c_str());
    page.key(Key::Back, 2);
    page.switchOn();
    for (const char* key : {"emergency-mode.title-on", "emergency-mode.radio", "emergency-mode.modem", "emergency-mode.gps"})
      TEST_ASSERT_TRUE_MESSAGE(page.says(t.get(key)), (language + " " + key).c_str());
    TEST_ASSERT_TRUE_MESSAGE(page.says(t.get("emergency-mode.search", {{"n", 30}})), language.c_str());
    page.key(Key::Down, 4);                                // the fifth row comes in from below
    TEST_ASSERT_TRUE_MESSAGE(page.says(t.get("emergency-mode.end")), language.c_str());
  });
}

void test_the_pictures_in_english_and_german() {
  for (const char* language : {"en", "de"}) {
    Page page(language);
    golden::expect(page.rig.frame, std::string("emergency_mode_off_") + language);
    page.type(page.rig.translator.get("emergency-mode.word"));
    golden::expect(page.rig.frame, std::string("emergency_mode_typed_") + language);
    page.key(Key::Select);
    golden::expect(page.rig.frame, std::string("emergency_mode_on_") + language);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_the_page_says_what_the_mode_does_and_which_word_to_type);
  RUN_TEST(test_only_the_whole_word_switches_it_on);
  RUN_TEST(test_capitals_count_like_small_letters_and_other_keys_are_not_taken);
  RUN_TEST(test_the_word_can_be_typed_on_the_keyboard_in_every_language);
  RUN_TEST(test_a_word_that_cannot_be_typed_is_replaced_by_the_english_one);
  RUN_TEST(test_back_deletes_and_with_an_empty_field_goes_back);
  RUN_TEST(test_what_was_typed_is_gone_when_the_page_is_opened_again);
  RUN_TEST(test_the_rows_show_the_state_and_switch);
  RUN_TEST(test_the_radio_of_an_sos_is_ended_on_the_sos_page);
  RUN_TEST(test_a_radio_that_did_not_start_is_said_in_its_row);
  RUN_TEST(test_ending_takes_two_presses_on_its_row);
  RUN_TEST(test_the_page_opens_on_the_switches_while_the_mode_is_on_and_back_leaves_it_on);
  RUN_TEST(test_a_tap_on_a_row_switches_it);
  RUN_TEST(test_both_faces_are_drawn_inside_the_screen_in_every_language);
  RUN_TEST(test_the_explanation_and_the_field_fit_on_the_page_in_the_shipped_languages);
  RUN_TEST(test_the_pictures_in_english_and_german);
  return UNITY_END();
}
