// Host tests for the page that sets the clock by hand (D-92): typing by key and by touch, the date in words before
// it is set, a date that does not exist, when the page may set the clock at all, and the layout in every language.
// allow-non-english: the catalogs under test contain German and French.

#include <unity.h>

#include <DeviceRig.h>
#include <Shows.h>
#include <ui/Fonts.h>
#include <ui/Text.h>
#include <ui/screens/SetClockScreen.h>

using namespace ui;

void setUp() {}
void tearDown() {}

namespace {

const Rect kContent = ScreenLayout::standard().content;

struct Page {
  DeviceRig rig;
  SetClockScreen screen;
  explicit Page(bool radio = true) : rig(ProfileBuilder().childName("Alex").radio(radio).build()), screen(rig.context()) {
    rig.clock.setEpochUtc(0);
    rig.run(AppCore::kAskForTimeAfterSeconds);
    screen.onEnter();
    draw();
  }
  void draw() { screen.render(rig.frame); }
  void type(const std::string& keys) {
    for (char c : keys) screen.handle(Input::text(static_cast<uint32_t>(c)));
    draw();
  }
  void key(Key k) {
    screen.handle(Input::pressed(k));
    draw();
  }
  bool says(const std::string& words, FontSize size = FontSize::Small) const { return shows::text(rig.frame, words, size, kContent); }
  bool saysWrapped(const std::string& words) const {
    for (std::string_view line : text::wrap(font(FontSize::Small), words, kContent.w - 12))
      if (!says(std::string(line))) return false;
    return true;
  }
};

}  // namespace

void test_the_line_above_the_field_asks_for_one_part_after_the_other() {
  Page page;
  TEST_ASSERT_TRUE(page.says("Day, two digits: 05"));
  TEST_ASSERT_TRUE(page.says("__.__.20__ __:__", FontSize::Text));
  page.type("24");
  TEST_ASSERT_TRUE(page.says("Month, two digits: 09"));
  page.type("12");
  TEST_ASSERT_TRUE(page.says("Year, two digits: 26"));
  page.type("26");
  TEST_ASSERT_TRUE(page.says("Hour, two digits: 07"));
  page.type("0");
  TEST_ASSERT_TRUE(page.says("24.12.2026 0_:__", FontSize::Text));
  page.type("1");
  TEST_ASSERT_TRUE(page.says("Minute, two digits: 30"));
}

void test_the_date_stands_there_in_words_before_it_is_set() {
  Page page;
  TEST_ASSERT_TRUE(page.saysWrapped("Set it exactly: with a wrong time, other radios may not notice that this one is in range."));
  page.type("2412260145");
  TEST_ASSERT_TRUE(page.says("Is this right?"));
  TEST_ASSERT_TRUE(page.says("Thursday"));
  TEST_ASSERT_TRUE(page.says("December 24, 2026"));
  TEST_ASSERT_EQUAL_UINT32(0, page.rig.clock.epochUtc());
  page.key(Key::Select);
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
  const AppCore::State::WallClock wall = page.rig.core.state().wall;
  TEST_ASSERT_TRUE(wall.known);
  TEST_ASSERT_EQUAL(24, wall.day);
  TEST_ASSERT_EQUAL(1 * 60 + 45, wall.minuteOfDay);
}

void test_without_the_radio_the_page_says_nothing_about_it() {
  Page page(false);
  TEST_ASSERT_FALSE(page.saysWrapped("Set it exactly: with a wrong time, other radios may not notice that this one is in range."));
}

void test_a_date_or_time_that_does_not_exist_is_said_and_not_set() {
  for (const char* wrong : {"3002261200", "3113261200", "0001261200", "2412262400", "2412261260", "2412191200", "2412701200"}) {
    Page page;
    page.type(wrong);
    TEST_ASSERT_TRUE_MESSAGE(page.says("That cannot be right"), wrong);
    page.key(Key::Select);
    TEST_ASSERT_TRUE_MESSAGE(page.rig.nav.calls.empty(), wrong);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, page.rig.clock.epochUtc(), wrong);
  }
}

void test_too_few_digits_set_nothing_and_more_than_ten_are_ignored() {
  Page page;
  page.type("241226014");
  page.key(Key::Select);
  TEST_ASSERT_EQUAL_UINT32(0, page.rig.clock.epochUtc());
  page.type("x+5999");
  TEST_ASSERT_TRUE(page.says("24.12.2026 01:45", FontSize::Text));
}

void test_back_deletes_and_goes_back_from_an_empty_field() {
  Page page;
  page.type("24");
  page.key(Key::Back);
  TEST_ASSERT_TRUE(page.says("2_.__.20__ __:__", FontSize::Text));
  page.key(Key::Back);
  TEST_ASSERT_TRUE(page.rig.nav.calls.empty());
  page.key(Key::Back);
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
}

void test_the_keys_on_the_screen_type_and_delete() {
  Page page;
  const int top = kContent.y + font(FontSize::Small).lineHeight() + 2 + font(FontSize::Text).lineHeight() + 6 + 2 + 3 * font(FontSize::Small).lineHeight();
  const int w = (kContent.w - 16) / 3, h = (kContent.bottom() - top - 20) / 4;
  TEST_ASSERT_GREATER_THAN(28, h);   // large enough for a finger
  const auto tap = [&](int i) {
    const bool used = page.screen.handle(Input::touch(kContent.x + 4 + (i % 3) * (w + 4) + w / 2, top + 4 + (i / 3) * (h + 4) + h / 2));
    page.draw();
    return used;
  };
  TEST_ASSERT_TRUE(tap(1));    // 2
  TEST_ASSERT_TRUE(tap(3));    // 4
  TEST_ASSERT_TRUE(tap(10));   // 0
  TEST_ASSERT_TRUE(page.says("24.0_.20__ __:__", FontSize::Text));
  TEST_ASSERT_TRUE(tap(11));   // delete
  TEST_ASSERT_TRUE(page.says("24.__.20__ __:__", FontSize::Text));
  TEST_ASSERT_FALSE(tap(9));   // the place without a key
}

void test_the_page_opens_empty() {
  Page page;
  page.type("24");
  page.screen.onEnter();
  page.draw();
  TEST_ASSERT_TRUE(page.says("__.__.20__ __:__", FontSize::Text));
}

void test_a_time_that_came_meanwhile_is_not_overwritten() {
  Page page;
  page.type("2412260145");
  page.rig.clock.setEpochUtc(rig::kTuesdayAfternoon);
  page.key(Key::Select);
  TEST_ASSERT_EQUAL_UINT32(rig::kTuesdayAfternoon, page.rig.clock.epochUtc());
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
}

void test_every_word_fits_in_every_language() {
  for (const char* language : {"en", "de", "fr", "cs", "sk"}) {
    Page page;
    page.rig.language(language);
    const Font& small = font(FontSize::Small);
    for (const char* key : {"set-clock.day", "set-clock.month", "set-clock.year", "set-clock.hour", "set-clock.minute", "set-clock.check", "set-clock.wrong"})
      TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(kContent.w - 8, text::width(small, page.rig.translator.get(key)), key);
    const std::string care = page.rig.translator.get("set-clock.care");
    TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(3, text::wrap(small, care, kContent.w - 12).size(), language);
  }
}

void test_the_pictures_in_english_and_german() {
  for (const char* language : {"en", "de"}) {
    Page page;
    page.rig.language(language);
    page.type("2412");
    golden::expect(page.rig.frame, std::string("set_clock_typing_") + language);
    page.type("260145");
    golden::expect(page.rig.frame, std::string("set_clock_check_") + language);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_the_line_above_the_field_asks_for_one_part_after_the_other);
  RUN_TEST(test_the_date_stands_there_in_words_before_it_is_set);
  RUN_TEST(test_without_the_radio_the_page_says_nothing_about_it);
  RUN_TEST(test_a_date_or_time_that_does_not_exist_is_said_and_not_set);
  RUN_TEST(test_too_few_digits_set_nothing_and_more_than_ten_are_ignored);
  RUN_TEST(test_back_deletes_and_goes_back_from_an_empty_field);
  RUN_TEST(test_the_keys_on_the_screen_type_and_delete);
  RUN_TEST(test_the_page_opens_empty);
  RUN_TEST(test_a_time_that_came_meanwhile_is_not_overwritten);
  RUN_TEST(test_every_word_fits_in_every_language);
  RUN_TEST(test_the_pictures_in_english_and_german);
  return UNITY_END();
}
