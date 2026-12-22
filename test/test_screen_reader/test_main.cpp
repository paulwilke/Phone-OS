// Host tests for the book reader's page in the device's frame (D-83): the shelf, a book's page with its footer,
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
#include <ui/Fonts.h>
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
    for (int i = 0; i < passes; ++i) reader.poll(now += 100);
    draw();
  }
  void draw() { screen.render(rig.frame); }
  void key(Key k) {
    screen.handle(Input::pressed(k));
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

void test_a_book_opens_with_its_footer_and_turns_by_key_and_by_tap() {
  Page page;
  page.open("Der lange Weg");
  TEST_ASSERT_TRUE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.keyed("Books"));
  TEST_ASSERT_TRUE(page.keyed("Options"));
  TEST_ASSERT_TRUE(page.says("0%"));
  TEST_ASSERT_EQUAL_size_t(0, page.reader.page());
  page.key(Key::Down);
  TEST_ASSERT_EQUAL_size_t(1, page.reader.page());
  page.screen.handle(Input::text(' '));   // the space bar turns too
  TEST_ASSERT_EQUAL_size_t(2, page.reader.page());
  page.key(Key::Up);
  TEST_ASSERT_EQUAL_size_t(1, page.reader.page());
  page.tap(kContent.x + kContent.w - 10, kContent.y + 50);   // right: on
  TEST_ASSERT_EQUAL_size_t(2, page.reader.page());
  page.tap(kContent.x + 10, kContent.y + 50);                // left third: back
  TEST_ASSERT_EQUAL_size_t(1, page.reader.page());
  page.key(Key::Back);
  TEST_ASSERT_FALSE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.says("Books"));
  TEST_ASSERT_TRUE(page.rig.nav.calls.empty());   // still on the page
  page.key(Key::Back);
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
}

void test_options_change_the_size_and_open_the_contents() {
  Page page;
  page.open("Ein kleines Buch");
  TEST_ASSERT_TRUE(page.reader.isOpen());
  TEST_ASSERT_TRUE(page.says("Kapitel 1"));
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.says("Options"));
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
  for (int i = 0; i < 40 && page.reader.chapter() == 0; ++i) page.key(Key::Down);
  TEST_ASSERT_EQUAL_size_t(2, page.reader.chapter());
  TEST_ASSERT_TRUE(page.saysWrapped(skipped));
  TEST_ASSERT_TRUE(page.says("Absatz"));   // the page is there under it (justified: one word)
  page.key(Key::Down);
  TEST_ASSERT_FALSE(page.saysWrapped(skipped));
  // The wait, the text size changed meanwhile: the part is reached all the same, at its start.
  Page other;
  other.store.put("/books/bibel.epub", oneLongChapter());
  other.screen.onLeave();
  other.screen.onEnter();
  other.poll(5);
  other.open("Kapitel");
  TEST_ASSERT_TRUE(other.reader.isOpen());
  for (int i = 0; i < 3; ++i) other.key(Key::Down);   // a page with a place of its own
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
  page.services.c.schoolTime = true;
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
  page.key(Key::Down);   // a page turned: ten minutes more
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
  RUN_TEST(test_a_book_opens_with_its_footer_and_turns_by_key_and_by_tap);
  RUN_TEST(test_options_change_the_size_and_open_the_contents);
  RUN_TEST(test_a_text_file_has_no_contents_entry);
  RUN_TEST(test_a_book_that_cannot_be_read_is_said_on_the_shelf);
  RUN_TEST(test_a_left_out_part_and_the_wait_are_said_on_the_book_page);
  RUN_TEST(test_school_time_closes_the_book_and_says_why);
  RUN_TEST(test_reading_keeps_the_device_unlocked_for_ten_minutes_after_the_last_key);
  RUN_TEST(test_every_view_is_drawn_inside_the_screen_in_every_language);
  return UNITY_END();
}
