// Host tests for the book reader's page in the device's frame (D-83): the shelf, a book's page with its status bar,
// turning by key and by tap, the options and the contents, books that cannot be read, school time, the device kept
// unlocked while reading, and every view inside the screen in every language.
// allow-non-english: the catalogs under test contain German and French, and the books are German.

#include <unity.h>

#include <DeviceRig.h>
#include <Shows.h>
#include <ZipBuilder.h>
#include <apps/reader/Reader.h>
#include <apps/reader/ReaderView.h>
#include <fakes/FakeConfigStore.h>
#include <ui/AppStatus.h>
#include <ui/Fonts.h>
#include <ui/StatusBar.h>
#include <ui/Text.h>
#include <ui/screens/AppHostScreen.h>

using namespace ui;

void setUp() {}
void tearDown() {}

namespace {

const Rect kContent = ScreenLayout::standard().content;

struct FakeServices : apps::Services {
  apps::Conditions c;
  apps::Conditions conditions() override { return c; }
  apps::LocalTime now() override { return {true, 2026, 12, 21, 14, 30, 5}; }
  void log(const std::string&) override {}
};

std::string prose(int paragraphs) {
  std::string t = "Der lange Weg\n\n";
  for (int i = 0; i < paragraphs; ++i)
    t += "Es war einmal ein armer Holzhacker, der wohnte mit seiner Frau und seinen zwei Kindern vor einem grossen "
         "Walde. Er hatte wenig zu beissen und zu brechen.\n\n";
  return t;
}

std::string paragraphs(int count) {
  std::string out;
  for (int i = 0; i < count; ++i)
    out += "<p>Absatz " + std::to_string(i) + ": Es war einmal ein armer Holzhacker, der wohnte vor einem Walde.</p>";
  return out;
}

// A book with a damaged chapter between two long ones (its title on the shelf: "Kapitel").
std::string bookWithAGap() {
  ziptest::ZipEntryOptions damaged;
  damaged.method = 12;
  return ziptest::epubWithChapters({paragraphs(30), "<p>kaputt</p>", paragraphs(30)}, {{}, damaged});
}

// A book of one chapter of 1.2 MB (a part far into it takes more than one pass of the loop to reach).
std::string oneLongChapter() { return ziptest::epubWithChapters({paragraphs(13000)}); }

struct Page {
  DeviceRig rig;
  FakeConfigStore store;
  FakeServices services;
  apps::Folder folder{store, "/books", apps::Folder::Names::Unicode};
  apps::reader::Reader reader{folder, services};
  apps::reader::ReaderView view{reader, rig.translator};
  AppHostScreen screen{rig.context(), view};
  uint32_t now = 1000;

  explicit Page(bool books = true) {
    if (books) {
      store.put("/books/weg.txt", prose(30));
      store.put("/books/kleines buch.epub", ziptest::smallEpub(3));
    } else {
      store.put("/books/bild.jpg", "x");
    }
    poll();
    screen.onEnter();
    poll(10);   // the titles
  }
  void poll(int passes = 1) {
    rig.poll();
    for (int i = 0; i < passes; ++i) reader.poll(now += 100);
    draw();
  }
  void draw() { screen.render(rig.frame); }
  void key(Key k) {
    screen.handle(Input::pressed(k));
    draw();
  }
  void space() {   // the space bar: the next page of a book
    screen.handle(Input::text(' '));
    draw();
  }
  void tap(int x, int y) {
    screen.handle(Input::touch(x, y));
    draw();
  }
  bool says(const std::string& text) {
    for (FontSize size : {FontSize::Text, FontSize::Small, FontSize::Large, FontSize::Tile, FontSize::BookSmall,
                          FontSize::BookLarge})
      for (bool focused : {false, true})
        if (shows::text(rig.frame, text, size, kContent, focused)) return true;
    return false;
  }
  // A text the page wraps over lines: said when the lines of one wrapping are all there.
  bool saysWrapped(const std::string& text) {
    if (says(text)) return true;
    for (int width = 120; width <= kContent.w; width += 2) {
      bool all = true;
      for (std::string_view line : text::wrap(font(FontSize::Small), text, width)) all = all && says(std::string(line));
      if (all) return true;
    }
    return false;
  }
  // A text in the status bar.
  bool barSays(const std::string& text) {
    return shows::text(rig.frame, text, FontSize::Small, ScreenLayout::standard().status);
  }
  // The status bar as drawn, against what drawTitleBar draws with the battery shown or not.
  bool barIsTitleBar(bool batteryLow) {
    FrameBuffer expected;
    expected.fillRect({0, 0, 240, 320}, false);
    const Rect bar = ScreenLayout::standard().status;
    drawTitleBar(expected, bar, view.statusTitle(), statusModelOf(rig.core.state()), batteryLow);
    return rig.frame.toAscii(bar) == expected.toAscii(bar);
  }
  bool keyed(const std::string& text) {
    for (bool focused : {false, true})
      if (shows::text(rig.frame, text, FontSize::Small, ScreenLayout::standard().softKeys, focused)) return true;
    return false;
  }
  // Opens the book with this title from the shelf.
  void open(const std::string& title) {
    for (int i = 0; i < 10 && !says(title); ++i) key(Key::Down);
    for (int i = 0; i < 10 && !(shows::text(rig.frame, title, FontSize::Text, kContent, true)); ++i) key(Key::Down);
    for (int i = 0; i < 10 && !(shows::text(rig.frame, title, FontSize::Text, kContent, true)); ++i) key(Key::Up);
    key(Key::Select);
  }
};

}  // namespace

void test_the_shelf_shows_the_books_by_their_titles() {
  Page page;
  TEST_ASSERT_TRUE(page.says("Books"));
  TEST_ASSERT_TRUE(page.says("Der lange Weg"));
  TEST_ASSERT_TRUE(page.says("Ein kleines Buch"));
  TEST_ASSERT_FALSE(page.says("weg"));   // not the file name
}

void test_an_empty_shelf_says_how_books_come_onto_the_card() {
  Page page(false);
  TEST_ASSERT_TRUE(page.saysWrapped(page.rig.translator.get("reader.empty")));
}

// A book's page: the status bar says the book and how far it is read instead of the network, the date and the
// battery; the soft keys are "Books" and "Options" and nothing else; the page turns by key and by tap: the upper
// third back, the lower two thirds on, wherever across. No arrow buttons (too small for a finger); the status bar
// names the keys until the first turn of a visit. Nothing is under the page: the text has the whole height.
void test_a_book_shows_its_title_and_progress_in_the_bar_and_turns_by_key_and_by_tap() {
  Page page;
  TEST_ASSERT_TRUE(page.barSays("Example"));   // the shelf: the device's bar
  page.open("Der lange Weg");
  TEST_ASSERT_TRUE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.keyed("Books"));
  TEST_ASSERT_TRUE(page.keyed("Options"));
  TEST_ASSERT_FALSE(page.view.keys().scroll);
  TEST_ASSERT_FALSE(page.barSays("Example"));
  const std::string hint = page.rig.translator.get("reader.keys");
  TEST_ASSERT_TRUE(page.barSays(hint));   // until the first turn, alone
  TEST_ASSERT_FALSE(page.barSays("0%"));
  TEST_ASSERT_FALSE(page.says(hint));
  // The text column: 4 pixels above and below, 8 to the left and 6 to the right (the right edge is ragged where a
  // verse ends; the text looked stuck to the left one).
  const Rect col = apps::reader::ReaderView::column(kContent);
  TEST_ASSERT_EQUAL_INT(kContent.h - 8, col.h);
  TEST_ASSERT_EQUAL_INT(234, col.h);   // 10 lines of the small size (22 pixels), 11 of 21 (D-83)
  TEST_ASSERT_EQUAL_INT(kContent.x + 8, col.x);
  TEST_ASSERT_EQUAL_INT(kContent.w - 14, col.w);
  TEST_ASSERT_EQUAL_size_t(0, page.reader.page());
  page.screen.handle(Input::text(' '));   // the space bar
  page.draw();
  TEST_ASSERT_EQUAL_size_t(1, page.reader.page());
  TEST_ASSERT_FALSE(page.barSays(hint));
  TEST_ASSERT_TRUE(page.barSays("Der lange Weg"));
  TEST_ASSERT_TRUE(page.barSays(page.view.percent(page.reader.perMille())));
  TEST_ASSERT_TRUE(page.reader.perMille() > 0);
  page.key(Key::Down);                            // the microphone and $ keys do not turn
  TEST_ASSERT_EQUAL_size_t(1, page.reader.page());
  page.key(Key::Up);
  TEST_ASSERT_EQUAL_size_t(1, page.reader.page());
  TEST_ASSERT_TRUE(page.screen.wantsShift());     // the stack gives the book page a Shift tapped alone
  page.key(Key::Shift);                           // either Shift key, tapped alone
  TEST_ASSERT_EQUAL_size_t(0, page.reader.page());
  page.space();
  page.space();
  page.key(Key::Shift);
  TEST_ASSERT_EQUAL_size_t(1, page.reader.page());
  const Rect area = kContent;
  const int third = area.y + area.h / 3;
  page.tap(area.x + 10, third + 5);                    // the lower two thirds, on the left too: on
  TEST_ASSERT_EQUAL_size_t(2, page.reader.page());
  page.tap(area.x + area.w - 10, area.y + area.h - 5);   // the foot: on
  TEST_ASSERT_EQUAL_size_t(3, page.reader.page());
  page.tap(area.x + area.w - 10, third - 5);           // the upper third, on the right too: back
  TEST_ASSERT_EQUAL_size_t(2, page.reader.page());
  page.tap(area.x + 10, area.y + 2);
  TEST_ASSERT_EQUAL_size_t(1, page.reader.page());
  TEST_ASSERT_FALSE(page.barSays(hint));
  // The next visit of the page names the keys again.
  page.screen.onLeave();
  page.screen.onEnter();
  page.poll();
  TEST_ASSERT_TRUE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.barSays(hint));
  page.tap(area.x + 10, area.y + 2);
  TEST_ASSERT_FALSE(page.barSays(hint));
  page.key(Key::Back);
  TEST_ASSERT_FALSE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.says("Books"));
  TEST_ASSERT_TRUE(page.barSays("Example"));
  TEST_ASSERT_TRUE(page.rig.nav.calls.empty());   // still on the page
  page.key(Key::Back);
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
}

// The battery stays in the bar of a book when it is low on the battery alone, as the safety signal it is; at a
// fuller battery, or low on the cable (the charge so far, not a warning), the bar is the book's alone.
void test_the_bar_of_a_book_keeps_the_battery_only_when_it_is_low() {
  Page page;
  page.open("Der lange Weg");
  page.space();   // the title and the progress instead of the keys' hint
  page.rig.power.setBattery(50);
  page.poll();
  TEST_ASSERT_TRUE(page.barIsTitleBar(false));
  TEST_ASSERT_FALSE(page.barIsTitleBar(true));
  page.rig.power.setBattery(10);
  page.poll();
  TEST_ASSERT_TRUE(page.barIsTitleBar(true));
  TEST_ASSERT_FALSE(page.barIsTitleBar(false));
  TEST_ASSERT_TRUE(page.barSays("Der lange Weg"));   // beside it, whole
  TEST_ASSERT_TRUE(page.barSays(page.view.percent(page.reader.perMille())));
  page.rig.power.plugInWithoutCharging();
  page.poll();
  TEST_ASSERT_TRUE(page.barIsTitleBar(false));
  page.rig.power.unplug();
  page.rig.power.setBattery(11);
  page.poll();
  TEST_ASSERT_TRUE(page.barIsTitleBar(false));
}

// The keys' hint, alone in the status bar, fits it whole beside a low battery in every shipped language. The pseudo-language, 40 % longer than any real one, is cut with an ellipsis there
// like any text too long for it.
void test_the_keys_hint_fits_the_bar_in_every_language() {
  languages::forEach([](const std::string& language, i18n::Translator&) {
    if (language == "qps-ploc") return;
    Page page;
    page.rig.language(language);
    page.screen.onLeave();
    page.screen.onEnter();
    page.poll(5);
    page.open("Der lange Weg");
    page.rig.power.setBattery(5);
    page.poll();
    TEST_ASSERT_TRUE(page.barIsTitleBar(true));
    const std::string hint = page.rig.translator.get("reader.keys");
    TEST_ASSERT_TRUE_MESSAGE(page.barSays(hint), (language + ": " + hint).c_str());
    const ui::Font& small = font(FontSize::Small);
    const int battery = 33 + 6;   // the battery's frame and the room beside it (StatusBar.cpp)
    const int room = ScreenLayout::standard().status.w - 4 - battery;
    TEST_ASSERT_TRUE_MESSAGE(text::width(small, hint) <= room, (language + ": " + hint + " " + std::to_string(text::width(small, hint)) + " of " + std::to_string(room)).c_str());
  });
}

// Two books with the same title (gedichte.txt begins with the poem "Erlkönig"): the one whose file is not named
// after the title is shown by its file's name, "Gedichte"; a title of its own looks as before.
void test_books_with_the_same_title_are_told_apart_on_the_shelf() {
  Page page;
  page.store.put("/books/gedichte.txt", "Erlkönig\n\nWer reitet so spät durch Nacht und Wind?\n");
  page.store.put("/books/erlkoenig.txt", "Erlkönig\n\nEs ist der Vater mit seinem Kind.\n");
  page.screen.onLeave();
  page.screen.onEnter();
  page.poll(10);
  for (int i = 0; i < 6; ++i) page.key(Key::Down);   // the list scrolls: every row is drawn once
  bool gedichte = false, erlkoenig = false, plain = false, brackets = false;
  for (int i = 0; i < 6; ++i) {
    gedichte = gedichte || page.says("Gedichte");
    erlkoenig = erlkoenig || page.says("Erlkönig");
    brackets = brackets || page.says("Erlkönig (gedichte)") || page.says("Erlkönig (erlkoenig)");
    plain = plain || page.says("Der lange Weg");
    page.key(Key::Up);
  }
  TEST_ASSERT_FALSE(page.screen.wantsShift());   // the shelf has no use for it
  TEST_ASSERT_TRUE(gedichte);
  TEST_ASSERT_TRUE(erlkoenig);
  TEST_ASSERT_TRUE(plain);
  TEST_ASSERT_FALSE(brackets);
  page.open("Gedichte");
  TEST_ASSERT_TRUE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.says("reitet"));   // gedichte.txt, not erlkoenig.txt
  TEST_ASSERT_FALSE(page.says("Vater"));
  page.space();                            // the bar says the book's name as the shelf does
  TEST_ASSERT_TRUE(page.barSays("Gedichte"));
  TEST_ASSERT_FALSE(page.barSays("Erlkönig"));
}

void test_options_change_the_size_and_open_the_contents() {
  Page page;
  page.open("Ein kleines Buch");
  TEST_ASSERT_TRUE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.says("Kapitel 1"));
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.says("Options"));
  TEST_ASSERT_TRUE(page.barSays("Example"));   // the device's bar: only the book's page has its title there
  TEST_ASSERT_TRUE(page.says(page.rig.translator.get("reader.larger")));
  TEST_ASSERT_TRUE(page.says(page.rig.translator.get("reader.contents")));
  const int size = page.reader.textSize();
  page.key(Key::Select);   // larger
  TEST_ASSERT_EQUAL_INT(size + 1, page.reader.textSize());
  TEST_ASSERT_TRUE(page.keyed("Options"));   // back on the book's page
  page.key(Key::Select);
  page.key(Key::Down);
  page.key(Key::Down);
  page.key(Key::Select);   // contents
  TEST_ASSERT_TRUE(page.says("Kapitel 3"));
  page.key(Key::Down);
  page.key(Key::Down);
  page.key(Key::Select);
  TEST_ASSERT_EQUAL_size_t(2, page.reader.chapter());
  TEST_ASSERT_TRUE(page.keyed("Options"));
  // Back from the options goes to the book, not to the shelf.
  page.key(Key::Select);
  page.key(Key::Back);
  TEST_ASSERT_TRUE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.keyed("Options"));
}

void test_a_text_file_has_no_contents_entry() {
  Page page;
  page.open("Der lange Weg");
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.says(page.rig.translator.get("reader.smaller")));
  TEST_ASSERT_FALSE(page.says(page.rig.translator.get("reader.contents")));
}

void test_a_book_that_cannot_be_read_is_said_on_the_shelf() {
  Page page;
  page.store.put("/books/kaputt.epub", "kein ZIP");
  page.screen.onLeave();
  page.screen.onEnter();
  page.poll(5);
  page.open("kaputt");
  TEST_ASSERT_FALSE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.says(page.rig.translator.get("reader.error.not-epub")));
}

// A part of the book that could not be read is said on the book's page, over the foot of the page, until the next
// turn; while a part far into a long chapter is being reached, the page says that the book is being opened.
void test_a_left_out_part_and_the_wait_are_said_on_the_book_page() {
  Page page;
  page.store.put("/books/luecke.epub", bookWithAGap());
  page.screen.onLeave();
  page.screen.onEnter();
  page.poll(5);
  page.open("Kapitel");
  TEST_ASSERT_TRUE(page.reader.isOpen());
  const std::string skipped = page.rig.translator.get("reader.error.skipped");
  for (int i = 0; i < 40 && page.reader.chapter() == 0; ++i) page.space();
  TEST_ASSERT_EQUAL_size_t(2, page.reader.chapter());
  TEST_ASSERT_TRUE(page.saysWrapped(skipped));
  TEST_ASSERT_TRUE(page.says("Absatz"));   // the page is there under it (justified: one word)
  page.space();
  TEST_ASSERT_FALSE(page.saysWrapped(skipped));
  // The wait, the text size changed meanwhile: the part is reached all the same, at its start.
  Page other;
  other.store.put("/books/bibel.epub", oneLongChapter());
  other.screen.onLeave();
  other.screen.onEnter();
  other.poll(5);
  other.open("Kapitel");
  TEST_ASSERT_TRUE(other.reader.isOpen());
  for (int i = 0; i < 3; ++i) other.space();   // a page with a place of its own
  TEST_ASSERT_EQUAL_size_t(3, other.reader.page());
  const size_t last = other.reader.chapterCount() - 1;
  TEST_ASSERT_TRUE(other.reader.goToChapter(last));
  other.reader.setTextSize(2);
  other.draw();
  const std::string opening = other.rig.translator.get("reader.opening");
  TEST_ASSERT_TRUE(other.reader.waiting());
  TEST_ASSERT_TRUE(other.saysWrapped(opening));
  TEST_ASSERT_FALSE(other.says("Absatz"));
  for (int i = 0; i < 100 && other.reader.waiting(); ++i) other.poll();
  TEST_ASSERT_FALSE(other.reader.waiting());
  TEST_ASSERT_FALSE(other.saysWrapped(opening));
  TEST_ASSERT_TRUE(other.says("Absatz"));
  TEST_ASSERT_EQUAL_size_t(last, other.reader.chapter());
  TEST_ASSERT_EQUAL_size_t(0, other.reader.page());
}

void test_school_time_closes_the_book_and_says_why() {
  Page page;
  page.open("Der lange Weg");
  TEST_ASSERT_TRUE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.screen.wantsShift());
  page.services.c.schoolTime = true;
  page.reader.poll(page.now += 100);   // the book is closed, the page not drawn yet: a Shift is no use any more
  TEST_ASSERT_FALSE(page.reader.isOpen());
  TEST_ASSERT_FALSE(page.screen.wantsShift());
  page.poll();
  TEST_ASSERT_FALSE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.says(page.rig.translator.get("reader.school-time")));
  page.key(Key::Select);
  TEST_ASSERT_FALSE(page.reader.isOpen());
}

void test_reading_keeps_the_device_unlocked_for_ten_minutes_after_the_last_key() {
  Page page;
  TEST_ASSERT_FALSE(page.screen.preventsAutoLock());   // the shelf does not
  page.open("Der lange Weg");
  TEST_ASSERT_TRUE(page.screen.preventsAutoLock());
  page.now += apps::reader::ReaderView::kAwakeWhileReadingMs - 1000;
  page.poll();
  TEST_ASSERT_TRUE(page.screen.preventsAutoLock());
  page.space();   // a page turned: ten minutes more
  page.now += apps::reader::ReaderView::kAwakeWhileReadingMs - 1000;
  page.poll();
  TEST_ASSERT_TRUE(page.screen.preventsAutoLock());
  page.now += 2000;
  page.poll();
  TEST_ASSERT_FALSE(page.screen.preventsAutoLock());
}

void test_every_view_is_drawn_inside_the_screen_in_every_language() {
  languages::forEach([](const std::string& language, i18n::Translator&) {
    // 0 the empty shelf, 1 the shelf, 2 a book's page, 3 the options, 4 the contents, 5 an error, 6 school time,
    // 7 the largest text, 8 a part left out, 9 the wait for a part far into a chapter.
    for (int view = 0; view < 10; ++view) {
      Page page(view != 0);
      page.rig.language(language);
      page.screen.onLeave();
      page.screen.onEnter();
      page.poll(5);
      if (view >= 2 && view <= 4) page.open("Ein kleines Buch");
      if (view >= 3 && view <= 4) page.key(Key::Select);
      if (view == 4) {
        page.key(Key::Down);
        page.key(Key::Down);
        page.key(Key::Select);
      }
      if (view == 5) {
        page.store.put("/books/kaputt.epub", ziptest::smallEpub(1, true, "META-INF/rights.xml", "<rights/>"));
        page.screen.onLeave();
        page.screen.onEnter();
        page.poll(5);
        page.open("Ein kleines Buch");   // the protected copy has the same title; one of the two fails
        if (page.reader.isOpen()) {
          page.key(Key::Back);
          page.key(Key::Down);
          page.key(Key::Select);
        }
      }
      if (view == 6) {
        page.services.c.schoolTime = true;
        page.poll();
        page.key(Key::Select);
      }
      if (view == 7) {
        page.open("Der lange Weg");
        page.reader.setTextSize(2);
        page.draw();
      }
      if (view == 8) {
        page.store.put("/books/luecke.epub", bookWithAGap());
        page.screen.onLeave();
        page.screen.onEnter();
        page.poll(5);
        page.open("Kapitel");
        page.reader.setTextSize(2);
        TEST_ASSERT_TRUE(page.reader.goToChapter(1));
        TEST_ASSERT_TRUE(page.reader.skipped());
        page.draw();
      }
      if (view == 9) {
        page.store.put("/books/bibel.epub", oneLongChapter());
        page.screen.onLeave();
        page.screen.onEnter();
        page.poll(5);
        page.open("Kapitel");
        page.reader.setTextSize(2);
        TEST_ASSERT_TRUE(page.reader.goToChapter(page.reader.chapterCount() - 1));
        TEST_ASSERT_TRUE(page.reader.waiting());
        page.draw();
      }
      FrameBuffer fb;
      page.screen.render(fb);
      bool outside = false;
      for (const auto& e : fb.clipEvents())
        if (language != "qps-ploc" || e.firstY < ScreenLayout::standard().softKeys.y) outside = true;
      TEST_ASSERT_FALSE_MESSAGE(outside, (language + " view " + std::to_string(view) + ":\n" + fb.describeClips()).c_str());
    }
  });
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_shelf_shows_the_books_by_their_titles);
  RUN_TEST(test_an_empty_shelf_says_how_books_come_onto_the_card);
  RUN_TEST(test_a_book_shows_its_title_and_progress_in_the_bar_and_turns_by_key_and_by_tap);
  RUN_TEST(test_the_bar_of_a_book_keeps_the_battery_only_when_it_is_low);
  RUN_TEST(test_options_change_the_size_and_open_the_contents);
  RUN_TEST(test_a_text_file_has_no_contents_entry);
  RUN_TEST(test_a_book_that_cannot_be_read_is_said_on_the_shelf);
  RUN_TEST(test_a_left_out_part_and_the_wait_are_said_on_the_book_page);
  RUN_TEST(test_school_time_closes_the_book_and_says_why);
  RUN_TEST(test_reading_keeps_the_device_unlocked_for_ten_minutes_after_the_last_key);
  RUN_TEST(test_every_view_is_drawn_inside_the_screen_in_every_language);
  RUN_TEST(test_the_keys_hint_fits_the_bar_in_every_language);
  RUN_TEST(test_books_with_the_same_title_are_told_apart_on_the_shelf);
  return UNITY_END();
}
