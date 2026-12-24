// Host tests for the radio page: the head line, the controls each state offers, the contacts with their way
// and age, writing to one, scrolling, and the layout in every language.
// allow-non-english: the catalogs under test contain German, French, Czech and Slovak.

#include <unity.h>

#include <DeviceRig.h>
#include <Shows.h>
#include <ui/Fonts.h>
#include <ui/Text.h>
#include <ui/screens/RadioScreen.h>

using namespace people;
using namespace ui;

void setUp() {}
void tearDown() {}

namespace {

const Rect kContent = ScreenLayout::standard().content;

Profile allowed(bool freeText = false) { return ProfileBuilder().childName("Alex").radio(true).freeText(freeText).build(); }

struct Page {
  DeviceRig rig;
  RadioScreen screen;
  Page() : rig(ProfileBuilder().childName("Alex").build()), screen(rig.context()) { start(); }
  explicit Page(Profile profile) : rig(std::move(profile)), screen(rig.context()) { start(); }
  void start() {
    rig.poll();
    screen.onEnter();
    draw();
  }
  // The radio runs and knows `Node One`, heard three minutes ago, directly.
  void radioRuns() {
    rig.radio.setUp(true);
    rig.radio.addPeer("Node One", true, rig.clock.epochUtc() - 180);
    rig.core.setRadio(&rig.radio);
    rig.poll();
    draw();
  }
  void draw() { screen.render(rig.frame); }
  void key(Key k) {
    screen.handle(Input::pressed(k));
    draw();
  }
  void down(int times) {
    for (int i = 0; i < times; ++i) key(Key::Down);
  }
  bool says(const std::string& words, FontSize size, bool onBlack = false) { return shows::text(rig.frame, words, size, kContent, onBlack); }
  bool saysWrapped(const std::string& words) {
    const auto lines = text::wrap(font(FontSize::Small), words, kContent.w - 12);
    for (std::string_view line : lines)
      if (!says(std::string(line), FontSize::Small)) return false;
    return !lines.empty();
  }
};

}  // namespace

// ---- the states -----------------------------------------------------------------------------------------

void test_where_the_profile_does_not_allow_the_radio_nothing_can_be_pressed() {
  Page page;
  TEST_ASSERT_TRUE(page.says("Radio: not allowed", FontSize::Small));
  TEST_ASSERT_TRUE(page.saysWrapped("The radio is not allowed on this device."));
  TEST_ASSERT_TRUE(page.screen.softKeys().action.empty());
  TEST_ASSERT_FALSE(page.screen.softKeys().scroll);
  TEST_ASSERT_FALSE(page.screen.handle(Input::pressed(Key::Select)));
  TEST_ASSERT_FALSE(page.rig.core.takeRadioStartRequest());
}

void test_an_allowed_radio_that_is_off_offers_to_switch_it_on() {
  Page page(allowed());
  TEST_ASSERT_TRUE(page.says("Radio: off", FontSize::Small));
  TEST_ASSERT_TRUE(page.says("Switch radio on", FontSize::Text, true));
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.rig.core.takeRadioStartRequest());              // the application starts it and attaches it
  TEST_ASSERT_EQUAL_STRING("Pick", page.screen.softKeys().action.c_str());
}

void test_a_radio_that_runs_with_nobody_in_range_says_so_and_that_it_reports_by_itself() {
  Page page(allowed());
  page.rig.radio.setUp(true);
  page.rig.core.setRadio(&page.rig.radio);
  page.rig.poll();
  page.draw();
  TEST_ASSERT_TRUE(page.says("Radio: nobody in range", FontSize::Small));
  TEST_ASSERT_TRUE(page.saysWrapped("Nobody heard yet. The radio reports by itself as soon as one is in range."));
  TEST_ASSERT_TRUE(page.says("Radio off", FontSize::Text, true));
  TEST_ASSERT_FALSE(page.says("Save mode: radio only", FontSize::Text, true));   // removed with version 4.0
}

void test_a_ready_radio_gives_the_strength_and_lists_its_contacts_with_way_and_age() {
  Page page(allowed());
  page.radioRuns();
  TEST_ASSERT_TRUE(page.says("Radio: ready, -95 dBm", FontSize::Small));
  TEST_ASSERT_TRUE(page.says("Node One", FontSize::Text));
  TEST_ASSERT_TRUE(page.says("direct \xC2\xB7 3 min ago", FontSize::Small));
  TEST_ASSERT_FALSE(page.saysWrapped("Nobody heard yet. The radio reports by itself as soon as one is in range."));
}

void test_an_unknown_strength_is_left_out_and_a_contact_that_goes_by_detours_without_a_time_is_told_so() {
  Page page(allowed());
  page.rig.radio.setUp(true);
  page.rig.radio.addPeer("Node Two", false, 0);
  page.rig.radio.setRssi(0);
  page.rig.core.setRadio(&page.rig.radio);
  page.rig.poll();
  page.draw();
  TEST_ASSERT_TRUE(page.says("Radio: ready", FontSize::Small));
  TEST_ASSERT_TRUE(page.says("via detours \xC2\xB7 heard", FontSize::Small));
}

void test_the_words_are_those_of_the_language_of_the_moment() {
  Page page(allowed());
  page.radioRuns();
  page.rig.language("de");
  page.draw();
  TEST_ASSERT_TRUE(page.says("Funk: bereit, -95 dBm", FontSize::Small));
  TEST_ASSERT_TRUE(page.says("direkt \xC2\xB7 vor 3 Min.", FontSize::Small));
  TEST_ASSERT_TRUE(page.says("Funk aus", FontSize::Text, true));
}

void test_the_page_says_that_the_radio_setting_holds_for_europe_only() {
  const std::string note = "The radio setting holds for Europe only (EU, 869 MHz).";
  Page off;                                                             // not allowed: no radio, no note
  TEST_ASSERT_FALSE(off.saysWrapped(note));
  Page page(allowed());
  TEST_ASSERT_TRUE(page.saysWrapped(note));
  page.radioRuns();
  TEST_ASSERT_TRUE(page.saysWrapped(note));
  page.rig.language("de");
  page.draw();
  TEST_ASSERT_TRUE(page.saysWrapped("Die Funkeinstellung gilt nur f\xC3\xBCr Europa (EU, 869 MHz)."));
  page.rig.language("fr");
  page.draw();
  TEST_ASSERT_TRUE(page.saysWrapped("Le r\xC3\xA9glage radio ne vaut que pour l'Europe (UE, 869 MHz)."));
  page.rig.language("cs");
  page.draw();
  TEST_ASSERT_TRUE(page.saysWrapped("Nastaven\xC3\xAD r\xC3\xA1" "dia plat\xC3\xAD jen pro Evropu (EU, 869 MHz)."));
  page.rig.language("sk");
  page.draw();
  TEST_ASSERT_TRUE(page.saysWrapped("Nastavenie r\xC3\xA1" "dia plat\xC3\xAD len pre Eur\xC3\xB3pu (E\xC3\x9A, 869 MHz)."));
}

void test_during_the_emergency_a_contact_can_be_written_to_without_free_text() {
  Page page(allowed(false));
  page.radioRuns();
  page.rig.modem.setNetwork("", 0);
  page.rig.poll();
  TEST_ASSERT_TRUE(page.rig.core.beginSos());
  TEST_ASSERT_TRUE(page.rig.core.chooseSos(SosPing::Kind::Emergency));
  page.rig.poll();
  page.draw();
  TEST_ASSERT_TRUE(page.rig.core.state().emergencyRadio);
  page.down(2);                                  // the stop and the search come first
  TEST_ASSERT_EQUAL_STRING("Write", page.screen.softKeys().action.c_str());
  TEST_ASSERT_TRUE(page.screen.handle(Input::pressed(Key::Select)));
  TEST_ASSERT_TRUE(page.rig.nav.opened(screen::kCompose));
  TEST_ASSERT_TRUE(page.rig.session.viaRadio);
}

void test_the_page_says_that_a_lora_antenna_is_ideally_screwed_on() {
  const std::string note = "Ideally a LoRa antenna is screwed on for the radio.";
  Page off;                                                             // not allowed: no radio, no note
  TEST_ASSERT_FALSE(off.saysWrapped(note));
  Page page(allowed());
  TEST_ASSERT_TRUE(page.saysWrapped(note));
  page.rig.language("de");
  page.draw();
  TEST_ASSERT_TRUE(page.saysWrapped("F\xC3\xBCr den Funk am besten eine LoRa-Antenne aufschrauben."));
  page.rig.language("fr");
  page.draw();
  TEST_ASSERT_TRUE(page.saysWrapped("Pour la radio, visser de pr\xC3\xA9" "f\xC3\xA9rence une antenne LoRa."));
  page.rig.language("cs");
  page.draw();
  TEST_ASSERT_TRUE(page.saysWrapped("Pro r\xC3\xA1" "dio je nejlep\xC5\xA1\xC3\xAD na\xC5\xA1roubovat ant\xC3\xA9nu LoRa."));
  page.rig.language("sk");
  page.draw();
  TEST_ASSERT_TRUE(page.saysWrapped("Pre r\xC3\xA1" "dio je najlep\xC5\xA1ie priskrutkova\xC5\xA5 ant\xC3\xA9nu LoRa."));
}

// D-67: the control that checks the mobile network is offered during the emergency only, and asks for one search.
void test_the_control_that_checks_the_mobile_network_is_offered_during_the_emergency_only() {
  Page page(allowed());
  page.radioRuns();
  TEST_ASSERT_FALSE(page.says("Check mobile network", FontSize::Text));
  page.rig.modem.setNetwork("", 0);
  page.rig.poll();
  TEST_ASSERT_TRUE(page.rig.core.beginSos());
  TEST_ASSERT_TRUE(page.rig.core.chooseSos(SosPing::Kind::Emergency));
  page.rig.poll();
  page.draw();
  TEST_ASSERT_TRUE(page.rig.core.state().emergencyRadio);
  TEST_ASSERT_FALSE(page.rig.core.state().cellularEnabled);
  TEST_ASSERT_TRUE(page.says("Check mobile network", FontSize::Text, true));   // focused
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.rig.core.state().cellularEnabled);                          // the modem searches
  page.rig.language("de");
  page.draw();
  TEST_ASSERT_TRUE(page.says("Mobilfunknetz", FontSize::Text, true));
  // The Czech and Slovak words wrap inside the button; each word is looked for on its own.
  page.rig.language("cs");
  page.draw();
  TEST_ASSERT_TRUE(page.says("Zkontrolovat", FontSize::Text, true));
  TEST_ASSERT_TRUE(page.says("s\xC3\xAD\xC5\xA5", FontSize::Text, true));
  page.rig.language("sk");
  page.draw();
  TEST_ASSERT_TRUE(page.says("Skontrolova\xC5\xA5", FontSize::Text, true));
  TEST_ASSERT_TRUE(page.says("sie\xC5\xA5", FontSize::Text, true));
}

// ---- the controls ------------------------------------------------------------------------------------------------

void test_radio_off_stops_the_radio_without_a_restart() {
  Page page(allowed());
  page.radioRuns();
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.rig.core.takeRadioStopRequest());
  TEST_ASSERT_FALSE(page.rig.core.restartRequested());             // what waits in the queue is lost by a restart (D-94)
}

void test_during_the_emergency_the_radio_is_not_switched_off_here() {
  Page page(allowed());
  page.rig.modem.setNetwork("", 0);
  page.rig.poll();
  page.rig.core.beginSos();
  page.rig.core.chooseSos(SosPing::Kind::Emergency);
  TEST_ASSERT_TRUE(page.rig.core.state().emergencyRadio);
  page.radioRuns();
  TEST_ASSERT_FALSE(page.says("Radio off", FontSize::Text));
  TEST_ASSERT_FALSE(page.says("Radio off", FontSize::Text, true));
  TEST_ASSERT_FALSE(page.rig.core.switchRadioOff());
  TEST_ASSERT_FALSE(page.rig.core.takeRadioStopRequest());
}

void test_back_from_writing_the_contact_is_selected_and_not_radio_off() {
  Page page(allowed());
  page.radioRuns();
  page.down(1);
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.rig.nav.opened(screen::kCompose));
  page.screen.onEnter();                                            // sent, and back (D-89)
  page.draw();
  TEST_ASSERT_TRUE(page.says("Node One", FontSize::Text, true));
  page.rig.session.recipient.clear();
  page.key(Key::Select);                                            // a second Enter writes again
  TEST_ASSERT_EQUAL_STRING("Node One", page.rig.session.recipient.c_str());
  TEST_ASSERT_FALSE(page.rig.core.takeRadioStopRequest());
}

// ---- the contacts -------------------------------------------------------------------------------------------------

void test_a_contact_can_be_written_to_with_and_without_free_text() {
  for (const bool freeText : {false, true}) {                      // the radio runs: everybody it hears (D-90)
    Page page(allowed(freeText));
    page.radioRuns();
    page.down(1);
    TEST_ASSERT_TRUE(page.says("Node One", FontSize::Text, true));
    TEST_ASSERT_EQUAL_STRING("Write", page.screen.softKeys().action.c_str());
    TEST_ASSERT_TRUE(page.screen.handle(Input::pressed(Key::Select)));
    TEST_ASSERT_TRUE(page.rig.nav.opened(screen::kCompose));
    TEST_ASSERT_EQUAL_STRING("Node One", page.rig.session.recipient.c_str());
    TEST_ASSERT_TRUE(page.rig.session.viaRadio);
  }
}

void test_a_long_name_is_shortened_inside_its_row() {
  Page page(allowed());
  page.rig.radio.setUp(true);
  page.rig.radio.addPeer("A radio contact with a very long name indeed", true, 0);
  page.rig.core.setRadio(&page.rig.radio);
  page.rig.poll();
  page.draw();
  FrameBuffer fb;
  page.screen.render(fb);
  TEST_ASSERT_FALSE_MESSAGE(fb.clipped(), fb.describeClips().c_str());
  TEST_ASSERT_TRUE(page.says(text::ellipsize(font(FontSize::Text), "A radio contact with a very long name indeed", kContent.w - 6 - 4 - 8), FontSize::Text));
}

void test_many_contacts_scroll_with_the_focus_and_the_last_can_be_reached() {
  Page page(allowed(true));
  page.rig.radio.setUp(true);
  for (int i = 0; i < 12; ++i) page.rig.radio.addPeer("Node " + std::to_string(i), true, 0);
  page.rig.core.setRadio(&page.rig.radio);
  page.rig.poll();
  page.draw();
  page.down(40);
  TEST_ASSERT_TRUE(page.says("Node 11", FontSize::Text, true));
  TEST_ASSERT_TRUE(page.screen.handle(Input::pressed(Key::Select)));
  TEST_ASSERT_EQUAL_STRING("Node 11", page.rig.session.recipient.c_str());
  page.key(Key::Up);
  page.key(Key::Up);
  TEST_ASSERT_TRUE(page.says("Node 9", FontSize::Text, true));
}

void test_selection_stops_at_the_first_row() {
  Page page(allowed());
  page.radioRuns();
  page.key(Key::Up);
  TEST_ASSERT_TRUE(page.says("Radio off", FontSize::Text, true));
}

void test_a_tap_selects_and_acts() {
  Page page(allowed(true));
  page.radioRuns();
  // The contact is the second row; find it by where its name is drawn.
  const Rect name = shows::where(page.rig.frame, "Node One", FontSize::Text, kContent).value();
  TEST_ASSERT_TRUE(page.screen.handle(Input::touch(name.x + 5, name.y + 5)));
  TEST_ASSERT_TRUE(page.rig.nav.opened(screen::kCompose));
  const Rect stop = shows::where(page.rig.frame, "Radio off", FontSize::Text, kContent, true).value();   // in focus: white on black
  TEST_ASSERT_TRUE(page.screen.handle(Input::touch(stop.x + 5, stop.y + 5)));
  TEST_ASSERT_TRUE(page.rig.core.takeRadioStopRequest());
}

void test_back_goes_back_and_the_arrows_are_offered_with_more_than_one_row() {
  Page page(allowed());
  page.radioRuns();
  TEST_ASSERT_TRUE(page.screen.softKeys().scroll);
  TEST_ASSERT_EQUAL_STRING("Back", page.screen.softKeys().back.c_str());
  TEST_ASSERT_TRUE(page.screen.handle(Input::pressed(Key::Back)));
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
  Page off(allowed());
  TEST_ASSERT_FALSE(off.screen.softKeys().scroll);                      // one button
}

// ---- layout ---------------------------------------------------------------------------------------------------------

// State 4 is the radio's emergency: the control that checks the mobile network is a row of its own (D-67).
void test_every_state_is_drawn_inside_the_screen_in_every_language() {
  languages::forEach([](const std::string& language, i18n::Translator&) {
    for (int state = 0; state < 5; ++state) {
      Page page(state == 0 ? ProfileBuilder().childName("Alex").build() : allowed(true));
      page.rig.language(language);
      if (state >= 2) {
        page.rig.radio.setUp(true);
        if (state >= 3) {
          page.rig.radio.addPeer("Node One", true, page.rig.clock.epochUtc() - 7200);
          page.rig.radio.addPeer("Node Two", false, 0);
        }
        page.rig.core.setRadio(&page.rig.radio);
        page.rig.poll();
      }
      if (state == 4) {
        page.rig.modem.setNetwork("", 0);
        page.rig.poll();
        TEST_ASSERT_TRUE(page.rig.core.beginSos());
        TEST_ASSERT_TRUE(page.rig.core.chooseSos(SosPing::Kind::Emergency));
        page.rig.poll();
        TEST_ASSERT_TRUE_MESSAGE(page.rig.core.state().emergencyRadio, language.c_str());
      }
      page.draw();
      FrameBuffer fb;
      page.screen.render(fb);
      // The pseudo-language is 40 % longer than any real one; the one action word beside the arrows may run
      // into the soft-key bar there (see docs/ui/screen-radio.md), the page itself may not.
      bool outside = false;
      for (const auto& e : fb.clipEvents())
        if (language != "qps-ploc" || e.firstY < ScreenLayout::standard().softKeys.y) outside = true;
      TEST_ASSERT_FALSE_MESSAGE(outside, (language + " state " + std::to_string(state) + ":\n" + fb.describeClips()).c_str());
    }
  });
}

void test_the_pictures_in_english_and_german() {
  for (const char* language : {"en", "de"}) {
    Page page(allowed());
    page.rig.language(language);
    page.radioRuns();
    golden::expect(page.rig.frame, std::string("radio_ready_") + language);
    Page off(allowed());
    off.rig.language(language);
    off.draw();
    golden::expect(off.rig.frame, std::string("radio_off_") + language);
  }
}

void test_a_running_radio_offers_to_set_the_clock_after_minutes_without_a_time() {
  Page page(allowed());
  page.rig.clock.setEpochUtc(0);
  page.radioRuns();
  TEST_ASSERT_FALSE(page.says("Set date and time", FontSize::Text));      // too early: it usually comes by itself
  page.down(1);
  TEST_ASSERT_TRUE(page.says("Node One", FontSize::Text, true));
  page.rig.run(AppCore::kAskForTimeAfterSeconds);
  page.draw();
  TEST_ASSERT_TRUE(page.says("Set date and time", FontSize::Text));
  TEST_ASSERT_TRUE(page.says("Node One", FontSize::Text, true));          // the row moved nobody's choice
  page.key(Key::Up);
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.rig.nav.opened(screen::kSetClock));
  page.key(Key::Down);
  page.rig.clock.setEpochUtc(rig::kTuesdayAfternoon);
  page.draw();
  TEST_ASSERT_FALSE(page.says("Set date and time", FontSize::Text));
  TEST_ASSERT_TRUE(page.says("Node One", FontSize::Text, true));
}

void test_a_radio_that_is_off_does_not_offer_to_set_the_clock() {
  Page page(allowed());
  page.rig.clock.setEpochUtc(0);
  page.rig.run(AppCore::kAskForTimeAfterSeconds);
  page.draw();
  TEST_ASSERT_FALSE(page.says("Set date and time", FontSize::Text));
}


// D-96: in the emergency mode the page works without the parents' switch.
void test_in_the_emergency_mode_the_radio_is_switched_on_and_off_without_a_restart() {
  Page page;                                               // the parents did not allow it
  page.rig.core.startEmergencyMode();
  page.rig.core.setCellularEnabled(false);
  page.draw();
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.rig.core.takeRadioStartRequest());
  page.radioRuns();
  TEST_ASSERT_TRUE(page.says("Radio off", FontSize::Text, true));
  TEST_ASSERT_TRUE(page.says("Node One", FontSize::Text) || page.says("Node One", FontSize::Small));
  page.down(1);
  page.key(Key::Select);                                   // "Check mobile network"
  TEST_ASSERT_TRUE(page.rig.core.state().cellularEnabled);
  page.key(Key::Up);
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.rig.core.takeRadioStopRequest());
  TEST_ASSERT_FALSE(page.rig.core.restartRequested());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_where_the_profile_does_not_allow_the_radio_nothing_can_be_pressed);
  RUN_TEST(test_an_allowed_radio_that_is_off_offers_to_switch_it_on);
  RUN_TEST(test_a_radio_that_runs_with_nobody_in_range_says_so_and_that_it_reports_by_itself);
  RUN_TEST(test_a_ready_radio_gives_the_strength_and_lists_its_contacts_with_way_and_age);
  RUN_TEST(test_an_unknown_strength_is_left_out_and_a_contact_that_goes_by_detours_without_a_time_is_told_so);
  RUN_TEST(test_the_words_are_those_of_the_language_of_the_moment);
  RUN_TEST(test_the_page_says_that_the_radio_setting_holds_for_europe_only);
  RUN_TEST(test_the_page_says_that_a_lora_antenna_is_ideally_screwed_on);
  RUN_TEST(test_the_control_that_checks_the_mobile_network_is_offered_during_the_emergency_only);
  RUN_TEST(test_during_the_emergency_a_contact_can_be_written_to_without_free_text);
  RUN_TEST(test_radio_off_stops_the_radio_without_a_restart);
  RUN_TEST(test_during_the_emergency_the_radio_is_not_switched_off_here);
  RUN_TEST(test_back_from_writing_the_contact_is_selected_and_not_radio_off);
  RUN_TEST(test_a_contact_can_be_written_to_with_and_without_free_text);
  RUN_TEST(test_a_long_name_is_shortened_inside_its_row);
  RUN_TEST(test_many_contacts_scroll_with_the_focus_and_the_last_can_be_reached);
  RUN_TEST(test_selection_stops_at_the_first_row);
  RUN_TEST(test_a_tap_selects_and_acts);
  RUN_TEST(test_back_goes_back_and_the_arrows_are_offered_with_more_than_one_row);
  RUN_TEST(test_every_state_is_drawn_inside_the_screen_in_every_language);
  RUN_TEST(test_the_pictures_in_english_and_german);
  RUN_TEST(test_a_running_radio_offers_to_set_the_clock_after_minutes_without_a_time);
  RUN_TEST(test_a_radio_that_is_off_does_not_offer_to_set_the_clock);
  RUN_TEST(test_in_the_emergency_mode_the_radio_is_switched_on_and_off_without_a_restart);
  return UNITY_END();
}
