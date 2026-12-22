// The book reader's shelf and reading (D-83): the books folder with its names, the shelf and the state file, text
// files in parts, opening, turning pages across chapters, the place kept over leaving and a size change, school
// time, and books that cannot be read.
// allow-non-english: the books under test are German.

#include <unity.h>

#include <string>
#include <vector>

#include <ZipBuilder.h>
#include <apps/reader/Book.h>
#include <apps/reader/Reader.h>
#include <apps/reader/Shelf.h>
#include <fakes/FakeConfigStore.h>
#include <ui/Fonts.h>
#include <ui/Text.h>

using namespace apps;
using namespace apps::reader;

void setUp() {}
void tearDown() {}

namespace {

struct FakeServices : Services {
  Conditions c;
  std::vector<std::string> lines;
  Conditions conditions() override { return c; }
  LocalTime now() override { return {true, 2026, 12, 21, 15, 0, 0}; }
  uint32_t ms = 0;
  uint32_t uptimeMs() override { return ms += 3; }
  void log(const std::string& line) override { lines.push_back(line); }
  std::vector<std::string> runs;   // "reader on", "reader off"
  void running(const char* app, bool on) override { runs.push_back(std::string(app) + (on ? " on" : " off")); }
  int32_t left = -1;
  int32_t stackLeft() override { return left; }
  bool logged(const std::string& part) const { return count(part) > 0; }
  int count(const std::string& part) const {
    int n = 0;
    for (const std::string& l : lines) n += l.find(part) != std::string::npos;
    return n;
  }
};

// About `bytes` of XHTML paragraphs, numbered: a novel in one file.
std::string novel(size_t bytes) {
  std::string out;
  for (int i = 0; out.size() < bytes; ++i)
    out += "<p>Absatz " + std::to_string(i) +
           ": Es war einmal ein armer Holzhacker, der wohnte mit seiner Frau und seinen zwei Kindern vor einem "
           "grossen Walde. Er hatte wenig zu beissen und zu brechen.</p>";
  return out;
}

std::string prose(int paragraphs) {
  std::string t = "Ein Titel\n\n";
  for (int i = 0; i < paragraphs; ++i)
    t += "Absatz " + std::to_string(i) +
         ": Es war einmal ein armer Holzhacker, der wohnte mit seiner Frau und seinen zwei Kindern vor einem grossen "
         "Walde. Er hatte wenig zu beissen und zu brechen.\n\n";
  return t;
}

struct Rig {
  FakeConfigStore store;
  FakeServices services;
  Folder folder{store, "/books", Folder::Names::Unicode};
  Reader reader{folder, services};
  uint32_t now = 0;
  Rig() {
    store.put("/books/kurz.txt", prose(3));
    store.put("/books/lang.txt", prose(40));
    store.put("/books/buch.epub", ziptest::smallEpub(3));
    store.put("/books/kaputt.epub", "kein ZIP");
    store.put("/books/bild.jpg", "x");
    reader.setInterfaceLanguage("de");
    reader.setArea(228, 200);
  }
  void poll(int passes = 1) {
    for (int i = 0; i < passes; ++i) reader.poll(now += 100);
  }
  std::string state() {
    std::string s;
    store.read("/books/reader.pos", s, 100000);
    return s;
  }
  // The line of a book in the state file.
  std::string line(const std::string& name) {
    const std::string s = state();
    const size_t at = s.find("book\t" + name + "\t");
    return at == std::string::npos ? std::string() : s.substr(at, s.find('\n', at) - at);
  }
};

}  // namespace

// ---- names -----------------------------------------------------------------------------------------------

void test_the_books_folder_takes_unicode_names_but_never_a_path() {
  for (const char* good : {"Grimms M\xc3\xa4rchen.epub", "Max und Moritz.txt", "\xc4\x8c\x65sk\xc3\xa9 poh\xc3\xa1\x64ky.epub", "a"})
    TEST_ASSERT_TRUE_MESSAGE(Folder::validUnicodeName(good), good);
  for (const char* bad : {"", ".", "..", "../x.txt", "a/b.txt", "a\\b.txt", ".hidden", "a:b.txt", "a*.txt", "a?.txt",
                          "a\"b", "a<b", "a>b", "a|b", "x.txt ", "x.", "a\tb", "a\x7f", "\xc3", "\xc0\xaf", "\xff"})
    TEST_ASSERT_FALSE_MESSAGE(Folder::validUnicodeName(bad), bad);
  TEST_ASSERT_TRUE(Folder::validUnicodeName(std::string(120, 'a')));
  TEST_ASSERT_FALSE(Folder::validUnicodeName(std::string(121, 'a')));
  TEST_ASSERT_FALSE(Folder::validUnicodeName("\xed\xa0\x80.txt"));   // a surrogate
  // The plain folders keep their narrow rule: the counter-check.
  TEST_ASSERT_FALSE(Folder::validName("M\xc3\xa4rchen.txt"));
  TEST_ASSERT_FALSE(Folder::validName("Max und Moritz.txt"));
}

void test_a_unicode_folder_reads_and_lists_such_names() {
  FakeConfigStore store;
  store.put("/books/M\xc3\xa4rchen.txt", "Text");
  store.put("/books/sub/x.txt", "nicht im Ordner");
  Folder books(store, "/books", Folder::Names::Unicode);
  Folder plain(store, "/books");
  TEST_ASSERT_EQUAL_size_t(1, books.list().size());
  TEST_ASSERT_EQUAL_size_t(0, plain.list().size());
  std::string out;
  TEST_ASSERT_TRUE(books.read("M\xc3\xa4rchen.txt", 0, out, 100));
  TEST_ASSERT_EQUAL_STRING("Text", out.c_str());
  TEST_ASSERT_FALSE(books.read("../books/M\xc3\xa4rchen.txt", 0, out, 100));
  TEST_ASSERT_FALSE(books.read("sub/x.txt", 0, out, 100));
}

// ---- the shelf -------------------------------------------------------------------------------------------

void test_the_shelf_lists_books_only_and_sorts_by_title() {
  Rig r;
  Shelf& shelf = r.reader.shelf();
  shelf.scan();
  TEST_ASSERT_EQUAL_size_t(4, shelf.books().size());   // not the picture, not the state file
  for (const ShelfBook& b : shelf.books()) TEST_ASSERT_TRUE(b.name != "bild.jpg");
  TEST_ASSERT_EQUAL_STRING("Max und Moritz", Shelf::displayName("Max_und_Moritz.epub").c_str());
  TEST_ASSERT_EQUAL_STRING("M\xc3\xa4rchen", Shelf::displayName("Ma\xcc\x88rchen.txt").c_str());   // as a Mac writes it
}

void test_titles_are_found_one_a_pass_and_kept() {
  Rig r;
  r.reader.enter();
  r.poll(10);
  const ShelfBook* epub = r.reader.shelf().find("buch.epub");
  const ShelfBook* text = r.reader.shelf().find("kurz.txt");
  TEST_ASSERT_EQUAL_STRING("Ein kleines Buch", epub->title.c_str());
  TEST_ASSERT_EQUAL_STRING("Ein Titel", text->title.c_str());
  TEST_ASSERT_TRUE(r.reader.shelf().find("kaputt.epub")->titleKnown);
  r.reader.leave();
  TEST_ASSERT_TRUE(r.state().find("Ein kleines Buch") != std::string::npos);
  // A new reader on the same card knows them without looking.
  Reader again(r.folder, r.services);
  again.enter();
  TEST_ASSERT_EQUAL_STRING("Ein kleines Buch", again.shelf().find("buch.epub")->title.c_str());
}

void test_a_replaced_file_forgets_its_place() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  r.reader.next();
  r.reader.next();
  r.reader.leave();
  TEST_ASSERT_TRUE(r.reader.shelf().find("lang.txt")->offset > 0);
  r.store.put("/books/lang.txt", prose(41));   // another book under the same name
  r.reader.shelf().scan();
  TEST_ASSERT_EQUAL_UINT32(0, r.reader.shelf().find("lang.txt")->offset);
  TEST_ASSERT_EQUAL_UINT32(0, r.reader.shelf().find("lang.txt")->lastRead);
}

void test_a_damaged_state_file_is_ignored() {
  Rig r;
  r.store.put("/books/reader.pos", "reader 1\nsize 9\nbook\tlang.txt\tx\t\t\nbook\n\x01\x02\nsize -1\n");
  r.reader.enter();
  TEST_ASSERT_EQUAL_INT(Shelf::kDefaultSize, r.reader.textSize());
  TEST_ASSERT_EQUAL_size_t(4, r.reader.shelf().books().size());
}

// A card that refuses to read the state file is not a card without one: the saved places are not written over,
// and come back once the file can be read. The counter-check: a missing file is written at once.
void test_a_state_file_that_cannot_be_read_is_never_written_over() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  for (int i = 0; i < 4; ++i) r.reader.next();
  r.reader.setTextSize(2);
  const size_t page = r.reader.page();
  r.reader.leave();
  const std::string saved = r.state();
  TEST_ASSERT_TRUE(saved.find("lang.txt") != std::string::npos);
  // Another start of the device, on a card that refuses every read of it for a while.
  r.store.put("/books/mitte.txt", prose(40));
  Reader fresh(r.folder, r.services);
  fresh.setArea(228, 200);
  r.store.failNextReads(3);
  fresh.enter();
  TEST_ASSERT_EQUAL_INT(Shelf::kDefaultSize, fresh.textSize());
  fresh.setTextSize(0);
  TEST_ASSERT_TRUE(fresh.open("mitte.txt"));
  for (int i = 0; i < 3; ++i) fresh.next();
  fresh.leave();
  for (int i = 0; i < 10; ++i) fresh.poll(Reader::kSaveEveryMs * (i + 2));
  TEST_ASSERT_EQUAL_STRING(saved.c_str(), r.state().c_str());   // nothing written over
  // The card answers again: the next visit has the places and the size, and the place read meanwhile.
  fresh.enter();
  TEST_ASSERT_EQUAL_INT(2, fresh.textSize());
  TEST_ASSERT_TRUE(fresh.shelf().find("mitte.txt")->offset > 0);
  TEST_ASSERT_TRUE(fresh.open("lang.txt"));
  TEST_ASSERT_EQUAL_size_t(page, fresh.page());
  // The counter-check: without a state file the shelf saves.
  FakeConfigStore store;
  store.put("/books/kurz.txt", prose(3));
  Folder folder(store, "/books", Folder::Names::Unicode);
  Reader empty(folder, r.services);
  empty.setArea(228, 200);
  empty.enter();
  TEST_ASSERT_TRUE(empty.open("kurz.txt"));
  empty.leave();
  std::string written;
  TEST_ASSERT_TRUE(store.read("/books/reader.pos", written, 100000));
  TEST_ASSERT_TRUE(written.find("kurz.txt") != std::string::npos);
}

// A listing that comes back short (a refused directory read ends it early, and it still counts as an answer)
// costs no place: the state file is asked for itself before it counts as missing, and a book that was missing
// from one listing has its place again at the next.
void test_a_short_listing_costs_no_place() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  for (int i = 0; i < 6; ++i) r.reader.next();
  r.reader.leave();
  const std::string before = r.line("lang.txt");
  TEST_ASSERT_FALSE(before.empty());
  // Another start of the device: its first listing is empty.
  Reader fresh(r.folder, r.services);
  fresh.setArea(228, 200);
  r.store.shortNextLists(1);
  fresh.enter();
  TEST_ASSERT_EQUAL_size_t(0, fresh.shelf().books().size());
  fresh.leave();
  fresh.enter();
  for (int i = 0; i < 5; ++i) fresh.poll(Reader::kSaveEveryMs * (i + 2));
  fresh.leave();
  TEST_ASSERT_EQUAL_STRING(before.c_str(), r.line("lang.txt").c_str());
  TEST_ASSERT_TRUE(fresh.shelf().find("lang.txt")->offset > 0);
  // The state file alone missing from the listing, and its size refused too: its text is asked for.
  Reader third(r.folder, r.services);
  third.setArea(228, 200);
  r.store.hideFromNextList("reader.pos");
  r.store.refuseNextSizes(1);
  third.enter();
  TEST_ASSERT_TRUE(third.shelf().find("lang.txt")->offset > 0);
  // A running device: one listing misses the book read, a book is read meanwhile, then the listing is whole.
  r.store.hideFromNextList("lang.txt");
  third.leave();
  third.enter();
  TEST_ASSERT_NULL(third.shelf().find("lang.txt"));
  TEST_ASSERT_TRUE(third.open("kurz.txt"));
  third.next();
  third.leave();   // saved: lang.txt is still on the card under its name and size, and keeps its line
  third.enter();
  TEST_ASSERT_TRUE(third.shelf().find("lang.txt")->offset > 0);
  third.leave();
  TEST_ASSERT_TRUE(r.state().find("lang.txt") != std::string::npos);
  TEST_ASSERT_TRUE(r.state().find("kurz.txt") != std::string::npos);
  // One listing misses the book read and the card refuses its size too, which is how it answers for a book taken
  // off: the line stays.
  const std::string kept = r.line("lang.txt");
  r.store.hideFromNextList("lang.txt");
  third.enter();
  TEST_ASSERT_TRUE(third.open("kurz.txt"));
  third.next();
  r.store.refuseNextSizes(1);
  third.leave();
  TEST_ASSERT_EQUAL_STRING(kept.c_str(), r.line("lang.txt").c_str());
  third.enter();   // listed again: its count of missed listings starts anew
  third.leave();
  // A book taken off the card loses its line once Shelf::kMissedListings listings in a row left it out (the
  // counter-check of the above).
  r.store.remove("/books/lang.txt");
  for (int visit = 1; visit <= Shelf::kMissedListings; ++visit) {
    third.enter();
    TEST_ASSERT_TRUE(third.open("kurz.txt"));
    third.next();
    third.leave();
    TEST_ASSERT_EQUAL_MESSAGE(visit < Shelf::kMissedListings, r.state().find("lang.txt") != std::string::npos,
                              std::to_string(visit).c_str());
  }
}

// At the first visit after a start the card hides the state file from the listing, refuses its size and its text:
// the scan takes it for none. The first save asks for it again before it writes, so no saved place is lost; a
// card that has none gets one.
void test_a_state_file_the_card_hides_at_a_start_is_asked_for_again_before_it_is_written() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("kurz.txt"));   // in the file at its start
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  for (int i = 0; i < 6; ++i) r.reader.next();
  r.reader.leave();
  const std::string before = r.line("lang.txt");
  TEST_ASSERT_FALSE(before.empty());
  Reader fresh(r.folder, r.services);
  fresh.setArea(228, 200);
  r.store.hideFromNextList("reader.pos");
  r.store.refuseNextSizes(1);
  r.store.refuseReads("/books/reader.pos");
  fresh.enter();
  TEST_ASSERT_EQUAL_UINT32(0, fresh.shelf().find("lang.txt")->offset);   // not known in this visit
  r.store.refuseReads("");
  // The child picks a size and reads in another book; closing it saves (the first save), the titles of the EPUBs
  // are looked for (more saves), and leaving saves again: the file's places stay, and so does this visit's reading
  // and its size.
  const int size = fresh.textSize() == 0 ? 2 : 0;
  fresh.setTextSize(size);
  TEST_ASSERT_TRUE(fresh.open("kurz.txt"));
  fresh.next();
  const uint32_t read = fresh.shelf().find("kurz.txt")->offset;
  TEST_ASSERT_TRUE(read > 0);
  fresh.close();
  for (int i = 0; i < 4; ++i) fresh.poll(Reader::kSaveEveryMs * (i + 2));
  TEST_ASSERT_TRUE(fresh.shelf().find("buch.epub")->titleKnown);
  TEST_ASSERT_TRUE(fresh.shelf().find("lang.txt")->offset > 0);   // shown again from the file
  fresh.leave();
  fresh.enter();
  fresh.leave();
  TEST_ASSERT_EQUAL_STRING(before.c_str(), r.line("lang.txt").c_str());
  TEST_ASSERT_TRUE(r.line("kurz.txt").find("\t" + std::to_string(read) + "\t") != std::string::npos);
  TEST_ASSERT_TRUE(r.state().find("size " + std::to_string(size) + "\n") != std::string::npos);
  TEST_ASSERT_EQUAL_STRING("kurz.txt", fresh.shelf().books()[0].name.c_str());   // read last, first on the shelf
  // The same, and at the save the card gives the file's size but still not its text: it is not written over.
  const std::string whole = (r.store.refuseReads(""), r.state());
  Reader again(r.folder, r.services);
  again.setArea(228, 200);
  r.store.hideFromNextList("reader.pos");
  r.store.refuseNextSizes(1);
  r.store.refuseReads("/books/reader.pos");
  again.enter();
  TEST_ASSERT_TRUE(again.open("lang.txt"));
  again.next();
  again.leave();
  r.store.refuseReads("");
  TEST_ASSERT_EQUAL_STRING(whole.c_str(), r.state().c_str());
  // No state file at all: the first save writes one.
  r.store.remove("/books/reader.pos");
  Reader first(r.folder, r.services);
  first.setArea(228, 200);
  first.enter();
  TEST_ASSERT_TRUE(first.open("kurz.txt"));
  first.next();
  first.leave();
  TEST_ASSERT_FALSE(r.line("kurz.txt").empty());
}

// A state file that can never be read (a bad block) is not written over at once, and the log says so once; after
// Shelf::kUnreadableVisits visits it is written anew from what the shelf holds, so that places are kept again.
void test_a_state_file_that_never_reads_is_written_anew_after_some_visits() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  r.reader.leave();
  const std::string before = r.state();
  const std::string path = "/books/reader.pos";
  auto onCard = [&] {
    r.store.refuseReads("");
    const std::string s = r.state();
    r.store.refuseReads(path);
    return s;
  };
  r.store.refuseReads(path);
  Reader fresh(r.folder, r.services);
  fresh.setArea(228, 200);
  for (int visit = 1; visit < Shelf::kUnreadableVisits; ++visit) {
    fresh.enter();
    TEST_ASSERT_TRUE(fresh.open("kurz.txt"));
    fresh.next();
    fresh.leave();
    TEST_ASSERT_EQUAL_STRING(before.c_str(), onCard().c_str());
  }
  TEST_ASSERT_EQUAL_INT(1, r.services.count("Reader: the file of the places (books/reader.pos) cannot be read"));
  fresh.enter();
  TEST_ASSERT_TRUE(fresh.open("kurz.txt"));
  fresh.leave();
  TEST_ASSERT_EQUAL_INT(1, r.services.count("is written anew"));
  r.store.refuseReads("");
  TEST_ASSERT_TRUE(r.state().find("kurz.txt") != std::string::npos);
  Reader later(r.folder, r.services);
  later.setArea(228, 200);
  later.enter();
  TEST_ASSERT_TRUE(later.shelf().find("kurz.txt")->lastRead > 0);
}

// A full card refuses the save: leaving and coming back (a call) keeps the place and the size from memory, which
// are newer than the file. A listing that fails leaves the shelf as it was.
void test_a_refused_save_loses_nothing_while_the_device_runs() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  r.reader.leave();
  r.reader.enter();   // the state file exists now and has been read
  r.store.failAllWrites(true);
  for (int i = 0; i < 6; ++i) r.reader.next();
  r.reader.setTextSize(0);
  const size_t page = r.reader.page();
  TEST_ASSERT_TRUE(page > 0);
  r.reader.leave();   // the save is refused
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.isOpen());
  TEST_ASSERT_EQUAL_INT(0, r.reader.textSize());
  TEST_ASSERT_EQUAL_size_t(page, r.reader.page());
  r.reader.leave();
  r.reader.enter();
  r.reader.close();
  TEST_ASSERT_TRUE(r.reader.shelf().find("lang.txt")->offset > 0);
  // The card stops answering a listing: the shelf stays.
  const size_t books = r.reader.shelf().books().size();
  r.store.failLists(true);
  r.reader.leave();
  r.reader.enter();
  TEST_ASSERT_EQUAL_size_t(books, r.reader.shelf().books().size());
  TEST_ASSERT_TRUE(r.reader.shelf().find("lang.txt")->offset > 0);
  // The card takes writes again: the place reaches it.
  r.store.failLists(false);
  r.store.failAllWrites(false);
  r.reader.leave();
  Shelf onCard(r.folder, r.services);
  onCard.scan();
  TEST_ASSERT_EQUAL_INT(0, onCard.textSize());
  TEST_ASSERT_TRUE(onCard.find("lang.txt")->offset > 0);
}

// An EPUB is marked as looked into on the card before it is opened for its title: one that brings the device down
// is not opened again at the next visit. A card that refuses the mark gets no EPUB opened.
void test_an_epub_is_marked_on_the_card_before_it_is_opened_for_its_title() {
  {
    Rig r;
    r.store.failAllWrites(true);
    r.reader.enter();
    r.poll(10);
    TEST_ASSERT_EQUAL_STRING("Ein Titel", r.reader.shelf().find("kurz.txt")->title.c_str());   // text files go on
    TEST_ASSERT_EQUAL_STRING("", r.reader.shelf().find("buch.epub")->title.c_str());       // no EPUB was opened
  }
  Rig r;
  r.reader.enter();
  // Pass by pass: whenever an EPUB has its title, the card already had its mark before.
  for (int i = 0; i < 10; ++i) {
    const std::string before = r.state();
    r.poll();
    for (const char* name : {"buch.epub", "kaputt.epub"}) {
      const ShelfBook* b = r.reader.shelf().find(name);
      if (b->titleKnown && before.find(name) == std::string::npos)
        TEST_ASSERT_TRUE_MESSAGE(r.state().find(name) != std::string::npos, name);
    }
  }
  TEST_ASSERT_EQUAL_STRING("Ein kleines Buch", r.reader.shelf().find("buch.epub")->title.c_str());
  TEST_ASSERT_TRUE(r.reader.shelf().find("kaputt.epub")->titleKnown);
}

// ---- text files in parts ---------------------------------------------------------------------------------

void test_a_long_text_file_is_read_in_parts_that_lose_nothing() {
  FakeConfigStore store;
  const std::string text = prose(400);   // about 60 KB
  store.put("/books/gross.txt", text);
  Folder folder(store, "/books", Folder::Names::Unicode);
  TextBook book(folder, "gross.txt");
  TEST_ASSERT_EQUAL(BookError::None, book.open());
  TEST_ASSERT_TRUE(book.chapterCount() >= 2);
  std::string all;
  for (size_t c = 0; c < book.chapterCount(); ++c) {
    std::string flow;
    TEST_ASSERT_EQUAL(BookError::None, book.chapter(c, flow));
    TEST_ASSERT_TRUE(flow.size() <= TextBook::kTextPart + 4096);
    all += flow;
  }
  // Every paragraph once and whole: the parts were cut between paragraphs.
  for (int i = 0; i < 400; ++i) {
    const std::string start = "Absatz " + std::to_string(i) + ": ";
    const size_t at = all.find(start);
    TEST_ASSERT_TRUE_MESSAGE(at != std::string::npos, start.c_str());
    TEST_ASSERT_TRUE(all.find(start, at + 1) == std::string::npos);
    TEST_ASSERT_TRUE(all.find("zu brechen.", at) < all.find('\n', at));
  }
}

// A UTF-16 file is cut into parts between whole characters, at blank lines (also of Windows line ends): nothing is
// lost or doubled, no paragraph of two lines is cut, and the title comes from its first line.
void test_a_long_utf16_text_file_is_read_in_parts_that_lose_nothing() {
  for (bool big : {false, true}) {
    FakeConfigStore store;
    std::string utf8;
    for (const char c : prose(400)) {
      if (c == '\n' && !big) utf8 += '\r';   // Windows line ends in one of the two
      utf8 += c;
    }
    for (size_t at; (at = utf8.find("Walde. Er")) != std::string::npos;) utf8.replace(at, 9, big ? "Walde.\nEr" : "Walde.\r\nEr");
    std::string bytes = big ? std::string("\xfe\xff") : std::string("\xff\xfe");
    for (size_t pos = 0; pos < utf8.size();) {
      const uint32_t cp = ui::text::decode(utf8, pos);   // all of the first plane
      bytes += big ? (char)(cp >> 8) : (char)(cp & 0xFF);
      bytes += big ? (char)(cp & 0xFF) : (char)(cp >> 8);
    }
    store.put("/books/breit.txt", bytes);
    Folder folder(store, "/books", Folder::Names::Unicode);
    TextBook book(folder, "breit.txt");
    TEST_ASSERT_EQUAL(BookError::None, book.open());
    TEST_ASSERT_EQUAL_STRING("Ein Titel", book.firstLine().c_str());
    TEST_ASSERT_TRUE(book.chapterCount() >= 4);
    std::string all;
    for (size_t c = 0; c < book.chapterCount(); ++c) {
      std::string flow;
      TEST_ASSERT_EQUAL(BookError::None, book.chapter(c, flow));
      all += flow;
    }
    for (int i = 0; i < 400; ++i) {
      const std::string start = "Absatz " + std::to_string(i) + ": ";
      const size_t at = all.find(start);
      TEST_ASSERT_TRUE_MESSAGE(at != std::string::npos, start.c_str());
      TEST_ASSERT_TRUE(all.find(start, at + 1) == std::string::npos);
      TEST_ASSERT_TRUE(all.find("zu brechen.", at) < all.find('\n', at));
    }
  }
  // A character whose UTF-16 holds the byte of a line end (U+010A, bytes 0A 01) does not end the title.
  FakeConfigStore store;
  store.put("/books/c.txt", std::string("\xff\xfe\x0a\x01\x69\x00\x0a\x00\x0a\x00\x54\x00", 12));
  Folder folder(store, "/books", Folder::Names::Unicode);
  TextBook book(folder, "c.txt");
  TEST_ASSERT_EQUAL(BookError::None, book.open());
  TEST_ASSERT_EQUAL_STRING("\xc4\x8ai", book.firstLine().c_str());
}

// ---- reading ---------------------------------------------------------------------------------------------

void test_pages_turn_through_the_chapters_of_an_epub() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("buch.epub"));
  TEST_ASSERT_EQUAL_STRING("Ein kleines Buch", r.reader.title().c_str());
  TEST_ASSERT_EQUAL_size_t(3, r.reader.chapterCount());
  TEST_ASSERT_EQUAL_STRING("Kapitel 1", r.reader.contents()[r.reader.chapter()].c_str());
  TEST_ASSERT_TRUE(r.reader.next());
  TEST_ASSERT_EQUAL_size_t(1, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.next());
  TEST_ASSERT_EQUAL_size_t(2, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.atEnd());
  TEST_ASSERT_EQUAL_UINT16(1000, r.reader.perMille());
  TEST_ASSERT_FALSE(r.reader.next());
  TEST_ASSERT_TRUE(r.reader.previous());
  TEST_ASSERT_EQUAL_size_t(1, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.goToChapter(0));
  TEST_ASSERT_FALSE(r.reader.previous());
  TEST_ASSERT_EQUAL_UINT16(0, r.reader.perMille());
  TEST_ASSERT_FALSE(r.reader.goToChapter(3));
}

void test_going_back_into_a_chapter_shows_its_last_page() {
  Rig r;
  r.store.put("/books/zwei.txt", prose(400));   // parts of many pages each
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("zwei.txt"));
  size_t turns = 0;
  while (r.reader.chapter() == 0 && r.reader.next()) ++turns;
  TEST_ASSERT_EQUAL_size_t(1, r.reader.chapter());
  TEST_ASSERT_EQUAL_size_t(0, r.reader.page());
  TEST_ASSERT_TRUE(r.reader.previous());
  TEST_ASSERT_EQUAL_size_t(0, r.reader.chapter());
  TEST_ASSERT_EQUAL_size_t(turns - 1, r.reader.page());
  TEST_ASSERT_EQUAL_size_t(r.reader.layout().pageCount() - 1, r.reader.page());
}

// A chapter that cannot be read is passed over with a notice: the next turn goes on behind it and says that a part
// was left out, and the turn after says nothing any more. A card that does not answer leaves the page as it is,
// with its error. The book: a long chapter, a damaged one, a short one, one of pictures, a last one.
void test_a_chapter_that_cannot_be_read_is_passed_over_with_a_notice() {
  Rig r;
  std::string longText;
  for (int i = 0; i < 30; ++i) longText += "<p>Absatz " + std::to_string(i) + ": Es war einmal ein armer Holzhacker, der wohnte vor einem grossen Walde.</p>";
  ziptest::ZipEntryOptions damaged;
  damaged.method = 12;
  r.store.put("/books/luecke.epub", ziptest::epubWithChapters({longText, "<p>kaputt</p>", "<p>Kurz.</p>",
                                                               "<p><img src=\"a.png\"/></p>", "<p>Das Ende.</p>"},
                                                              {{}, damaged}));
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("luecke.epub"));
  while (r.reader.chapter() == 0 && r.reader.next()) {
  }
  TEST_ASSERT_EQUAL_size_t(2, r.reader.chapter());   // past the damaged one
  TEST_ASSERT_TRUE(r.reader.skipped());
  TEST_ASSERT_EQUAL(BookError::NotEpub, r.reader.lastError());
  TEST_ASSERT_TRUE(r.services.logged("Reader: chapter 2 could not be read"));
  TEST_ASSERT_TRUE(r.reader.next());                  // past the pictures, which are no error
  TEST_ASSERT_EQUAL_size_t(4, r.reader.chapter());
  TEST_ASSERT_FALSE(r.reader.skipped());
  TEST_ASSERT_EQUAL(BookError::None, r.reader.lastError());
  // Back: over the damaged chapter again, to the last page of the first.
  TEST_ASSERT_TRUE(r.reader.goToChapter(2));
  TEST_ASSERT_TRUE(r.reader.previous());
  TEST_ASSERT_EQUAL_size_t(0, r.reader.chapter());
  TEST_ASSERT_EQUAL_size_t(r.reader.layout().pageCount() - 1, r.reader.page());
  TEST_ASSERT_TRUE(r.reader.skipped());
  // From the contents, straight to the damaged chapter: the one after it, with the notice.
  TEST_ASSERT_TRUE(r.reader.goToChapter(1));
  TEST_ASSERT_EQUAL_size_t(2, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.skipped());
  // A card that does not answer: the page stays, with the error, and nothing is passed over.
  TEST_ASSERT_TRUE(r.reader.goToChapter(0));
  TEST_ASSERT_TRUE(r.reader.next());
  const size_t page = r.reader.page();
  r.store.failNextReads(1000);
  TEST_ASSERT_FALSE(r.reader.goToChapter(4));
  TEST_ASSERT_EQUAL(BookError::Unreadable, r.reader.lastError());
  TEST_ASSERT_FALSE(r.reader.skipped());
  TEST_ASSERT_EQUAL_size_t(0, r.reader.chapter());
  TEST_ASSERT_EQUAL_size_t(page, r.reader.page());
  // A read refused while getting ready (the reading then says so without reading again), the chapter after it
  // readable: the reader still stays, it does not pass over a chapter that the card may give at the next try.
  r.store.failNextReads(1);
  TEST_ASSERT_FALSE(r.reader.goToChapter(2));
  TEST_ASSERT_EQUAL(BookError::Unreadable, r.reader.lastError());
  TEST_ASSERT_EQUAL_size_t(0, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.goToChapter(2));   // the next try
  TEST_ASSERT_FALSE(r.reader.skipped());
  r.store.failNextReads(0);
  // A book whose place is in the damaged chapter opens behind it, with the notice.
  r.reader.goToChapter(2);
  r.reader.close();
  ShelfBook* b = r.reader.shelf().find("luecke.epub");
  TEST_ASSERT_NOT_NULL(b);
  b->chapter = 1;
  b->offset = 0;
  TEST_ASSERT_TRUE(r.reader.open("luecke.epub"));
  TEST_ASSERT_EQUAL_size_t(2, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.skipped());
  // A place in a damaged last chapter: nothing from there on can be read, the book opens at its start.
  r.store.put("/books/ende.epub", ziptest::epubWithChapters({longText, "<p>Kurz.</p>", "<p>kaputt</p>"},
                                                            {{}, {}, damaged}));
  r.reader.close();
  r.reader.leave();
  r.reader.enter();
  ShelfBook* e = r.reader.shelf().find("ende.epub");
  TEST_ASSERT_NOT_NULL(e);
  e->chapter = 2;
  TEST_ASSERT_TRUE(r.reader.open("ende.epub"));
  TEST_ASSERT_EQUAL_size_t(0, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.skipped());
}

// How far a book of chapters is read counts the chapters before the one shown (the owner saw 0 % in the third
// chapter of nine, 2026-12-22): nine chapters of one size start at a ninth each, wherever they are reached from,
// and the number rises page by page inside every chapter.
void test_the_progress_counts_the_chapters_before_and_rises_in_every_chapter() {
  Rig r;
  std::vector<std::string> chapters;
  for (int c = 0; c < 9; ++c) chapters.push_back(novel(3000));
  r.store.put("/books/streiche.epub", ziptest::epubWithChapters(chapters));
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("streiche.epub"));
  TEST_ASSERT_EQUAL_size_t(9, r.reader.chapterCount());
  for (size_t c : {2u, 0u, 5u, 8u, 3u}) {   // from the contents, in any order
    TEST_ASSERT_TRUE(r.reader.goToChapter(c));
    TEST_ASSERT_EQUAL_size_t(c, r.reader.chapter());
    TEST_ASSERT_UINT16_WITHIN(5, c * 1000 / 9, r.reader.perMille());
  }
  TEST_ASSERT_TRUE(r.reader.goToChapter(0));
  uint16_t read = 0;
  std::vector<int> rises(9, 0);
  while (r.reader.next()) {
    const uint16_t now = r.reader.perMille();
    TEST_ASSERT_TRUE(now >= read);
    if (r.reader.page() > 0 && now > read) ++rises[r.reader.chapter()];
    if (r.reader.page() == 0) TEST_ASSERT_UINT16_WITHIN(5, r.reader.chapter() * 1000 / 9, now);
    read = now;
  }
  for (size_t c = 0; c < 9; ++c) TEST_ASSERT_TRUE_MESSAGE(rises[c] >= 2, std::to_string(c).c_str());
  TEST_ASSERT_EQUAL_UINT16(1000, r.reader.perMille());
}

// A novel in one XHTML file of 600 KB between a cover and a colophon opens on the cover and reads through all of
// it, a part at a time (each part a chapter here, the contents naming the chapter once). Every chapter shown logs
// one line with its times, for reading over USB.
void test_a_novel_in_one_file_reads_through_in_parts() {
  Rig r;
  r.store.put("/books/roman.epub",
              ziptest::epubWithChapters({"<p>Titelbild</p>", novel(600 * 1024), "<p>Kolophon.</p>"},
                                        {{}, [] { ziptest::ZipEntryOptions o; o.deflate = true; return o; }(), {}},
                                        true, {"Titel", "Der Roman", "Kolophon"}));
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("roman.epub"));
  TEST_ASSERT_EQUAL_size_t(0, r.reader.chapter());
  const size_t chapters = r.reader.chapterCount();
  TEST_ASSERT_TRUE(chapters >= 6);   // cover, 4 or more parts, colophon
  const std::vector<std::string> contents = r.reader.contents();
  TEST_ASSERT_EQUAL_size_t(chapters, contents.size());
  TEST_ASSERT_EQUAL_STRING("Der Roman", contents[1].c_str());
  for (size_t c = 2; c + 1 < chapters; ++c) TEST_ASSERT_EQUAL_STRING("", contents[c].c_str());
  TEST_ASSERT_EQUAL_STRING("Kolophon", contents[chapters - 1].c_str());
  TEST_ASSERT_EQUAL_INT(1, r.services.count("Reader: chapter 1 of "));
  r.reader.setTextSize(2);   // laid out again: no second line
  r.reader.layout();
  TEST_ASSERT_EQUAL_INT(1, r.services.count("Reader: chapter 1 of "));
  TEST_ASSERT_TRUE(r.services.logged(" bytes of text read in "));
  TEST_ASSERT_TRUE(r.services.logged(" ms, laid out in "));
  uint16_t read = 0;
  std::string seen;
  int turns = 0;
  while (r.reader.next()) {
    TEST_ASSERT_FALSE(r.reader.skipped());
    TEST_ASSERT_TRUE(r.reader.perMille() >= read);
    read = r.reader.perMille();
    if (r.reader.page() == 0) seen += std::to_string(r.reader.chapter()) + " ";
    ++turns;
  }
  TEST_ASSERT_EQUAL_size_t(chapters - 1, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.atEnd());
  TEST_ASSERT_TRUE(turns > 500);
  std::string all;
  for (size_t c = 1; c < chapters; ++c) all += std::to_string(c) + " ";
  TEST_ASSERT_EQUAL_STRING(all.c_str(), seen.c_str());
  for (size_t c = 1; c <= chapters; ++c)
    TEST_ASSERT_EQUAL_INT(1, r.services.count("Reader: chapter " + std::to_string(c) + " of " + std::to_string(chapters) + ": "));
  TEST_ASSERT_TRUE(r.reader.layout().lines().size() > 0);
}

// A place far into a long chapter is reached over several passes of the loop, the page saying so meanwhile; a turn
// waits. A place near the start needs no wait.
void test_a_place_far_into_a_long_chapter_is_reached_over_several_passes() {
  Rig r;
  r.store.put("/books/bibel.epub", ziptest::epubWithChapters({novel(3 * 1024 * 1024)}));
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("bibel.epub"));
  TEST_ASSERT_FALSE(r.reader.waiting());
  const size_t last = r.reader.chapterCount() - 1;
  TEST_ASSERT_TRUE(last >= 20);
  for (int i = 0; i < 3; ++i) r.reader.next();
  TEST_ASSERT_TRUE(r.reader.goToChapter(last));
  TEST_ASSERT_TRUE(r.reader.waiting());
  r.reader.setArea(200, 180);   // a new size meanwhile: the place being reached (the start) stays
  TEST_ASSERT_FALSE(r.reader.next());
  TEST_ASSERT_FALSE(r.reader.atEnd());
  int passes = 0;
  while (r.reader.waiting() && passes < 100) {
    r.poll();
    ++passes;
  }
  TEST_ASSERT_FALSE(r.reader.waiting());
  TEST_ASSERT_TRUE(passes >= 4);   // 3 MB in steps of Reader::kStepBytes
  TEST_ASSERT_EQUAL_size_t(last, r.reader.chapter());
  TEST_ASSERT_EQUAL_size_t(0, r.reader.page());
  TEST_ASSERT_TRUE(r.services.logged("Reader: reached after "));
  r.reader.setArea(228, 200);   // as the fresh reader below
  for (int i = 0; i < 3; ++i) r.reader.next();
  const size_t page = r.reader.page();
  // Another start of the device: the book opens there again, over several passes.
  r.reader.leave();
  Reader fresh(r.folder, r.services);
  fresh.setArea(228, 200);
  fresh.enter();
  TEST_ASSERT_TRUE(fresh.open("bibel.epub"));
  TEST_ASSERT_TRUE(fresh.waiting());
  for (int i = 0; i < 100 && fresh.waiting(); ++i) fresh.poll(1000 + i * 100);
  TEST_ASSERT_EQUAL_size_t(last, fresh.chapter());
  TEST_ASSERT_EQUAL_size_t(page, fresh.page());
  // The card stops answering on the way: the book is closed with the reason, not opened elsewhere.
  fresh.leave();
  Reader third(r.folder, r.services);
  third.setArea(228, 200);
  third.enter();
  TEST_ASSERT_TRUE(third.open("bibel.epub"));
  TEST_ASSERT_TRUE(third.waiting());
  r.store.failNextReads(1000000);
  for (int i = 0; i < 100 && third.waiting(); ++i) third.poll(1000 + i * 100);
  TEST_ASSERT_FALSE(third.isOpen());
  TEST_ASSERT_EQUAL(BookError::Unreadable, third.lastError());
  TEST_ASSERT_TRUE(r.services.logged("Reader: a book could not be opened: the card gave no bytes"));
  r.store.failNextReads(0);
}

// Books with the same title, case aside, say their file names on the shelf; a title of its own is shown as it is.
void test_books_with_the_same_title_say_their_file_names() {
  const auto book = [](const char* name, const char* title) {
    ShelfBook b;
    b.name = name;
    b.title = title;
    return b;
  };
  const auto labels = [](const std::vector<ShelfBook>& books) {
    std::string all;
    for (const std::string& l : Shelf::labels(books)) all += l + "|";
    return all;
  };
  // gedichte.txt begins with "Erlkönig", the title of erlkoenig.txt too: the file not named after it gives its name.
  TEST_ASSERT_EQUAL_STRING("Erlkönig|Gedichte|Max und Moritz|",
                           labels({book("erlkoenig.txt", "Erlkönig"), book("gedichte.txt", "Erlkönig"),
                                   book("max.epub", "Max und Moritz")}).c_str());
  // Named after the title: case, accents, spaces and dashes aside, an umlaut as "oe" or as "o". The other's name
  // starts with a capital, "-" and "_" are spaces.
  TEST_ASSERT_EQUAL_STRING("Gesammelte werke|Erlkönig|",
                           labels({book("gesammelte-werke.txt", "Erlkönig"), book("Erlkonig.epub", "Erlkönig")}).c_str());
  TEST_ASSERT_EQUAL_STRING("Max und Moritz|Max|",
                           labels({book("max-und-moritz.epub", "Max und Moritz"), book("max.txt", "Max und Moritz")}).c_str());
  TEST_ASSERT_EQUAL_STRING("Große Straße|Lesebuch|",
                           labels({book("grosse_strasse.txt", "Große Straße"), book("lesebuch.txt", "Große Straße")}).c_str());
  TEST_ASSERT_EQUAL_STRING("DÁŠEŇKA|Čítanka pro děti|",
                           labels({book("dasenka.txt", "DÁŠEŇKA"), book("čítanka_pro-děti.txt", "Dášeňka")}).c_str());
  // A file name of a dash or an underscore only has no name to show: title and file name, all three of them, since
  // their names stay the same; a blank file name in brackets is the whole one.
  TEST_ASSERT_EQUAL_STRING("Erlkönig (-)|Erlkönig (erlkoenig)|Erlkönig (_.txt)|",
                           labels({book("-.txt", "Erlkönig"), book("erlkoenig.txt", "Erlkönig"), book("_.txt", "Erlkönig")}).c_str());
  // The dotless i becomes a plain capital I, not the dotted one.
  TEST_ASSERT_EQUAL_STRING("Ilık su|Erlkönig|", labels({book("ılık_su.txt", "Erlkönig"), book("erlkoenig.txt", "Erlkönig")}).c_str());
  // Both named after it, or both not: their names would be the same again, so title and file name.
  TEST_ASSERT_EQUAL_STRING("Max und Moritz (Max.txt)|Max und Moritz (max.epub)|",
                           labels({book("Max.txt", "Max und Moritz"), book("max.epub", "Max und Moritz")}).c_str());
  TEST_ASSERT_EQUAL_STRING("Erlkönig (erlkoenig.txt)|Erlkönig (erlkoenig.epub)|",
                           labels({book("erlkoenig.txt", "Erlkönig"), book("erlkoenig.epub", "Erlkönig")}).c_str());
  // A file's name that is another book's title: both say their titles and file names.
  TEST_ASSERT_EQUAL_STRING("Erlkönig (gedichte)|Gedichte (anthologie)|Erlkönig|",
                           labels({book("gedichte.txt", "Erlkönig"), book("anthologie.epub", "Gedichte"),
                                   book("erlkoenig.txt", "Erlkönig")}).c_str());
  // A book without a title, shown by its file name, that another book has as its title.
  TEST_ASSERT_EQUAL_STRING("erlkönig|Gedichte|", labels({book("erlkönig.txt", ""), book("gedichte.txt", "Erlkönig")}).c_str());
  TEST_ASSERT_EQUAL_STRING("anfang.txt|anfang.epub|kleines buch|",
                           labels({book("anfang.txt", ""), book("anfang.epub", ""), book("kleines_buch.txt", "")}).c_str());
  // Titles that only look alike stay as they are: a title is the same only letter for letter, case aside.
  TEST_ASSERT_EQUAL_STRING("Erlkönig|Erlkonig|", labels({book("a.txt", "Erlkönig"), book("b.txt", "Erlkonig")}).c_str());
}

// The crash lock covers the reader from the start of its page, before the shelf's scan, to its end, after the last
// save; the chapter line says the room left on the loop's stack where the host measures it.
void test_the_reader_says_when_it_runs_and_the_room_on_the_stack() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_EQUAL_size_t(1, r.services.runs.size());
  TEST_ASSERT_EQUAL_STRING("reader on", r.services.runs[0].c_str());
  TEST_ASSERT_TRUE(r.reader.open("kurz.txt"));
  TEST_ASSERT_FALSE(r.services.logged("stack left"));
  r.reader.close();
  r.services.left = 9312;
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  TEST_ASSERT_TRUE(r.services.logged(", stack left 9312 bytes"));
  r.reader.leave();
  TEST_ASSERT_EQUAL_size_t(2, r.services.runs.size());
  TEST_ASSERT_EQUAL_STRING("reader off", r.services.runs[1].c_str());
  // The mark is set before the scan reads the card: a scan that fails is inside it.
  r.store.failLists(true);
  r.reader.enter();
  TEST_ASSERT_EQUAL_STRING("reader on", r.services.runs.back().c_str());
  r.reader.leave();
  TEST_ASSERT_EQUAL_STRING("reader off", r.services.runs.back().c_str());
}

// A visit that found no state file at first (the card hid it) opens a book the file has far into it: the book opens
// at its start, and the file's place stays the book's until this visit reads past it. A write refused after the
// file is taken keeps this visit's reading for the next try.
void test_a_place_the_late_state_file_has_further_on_is_kept() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  for (int i = 0; i < 6; ++i) r.reader.next();
  r.reader.leave();
  // A book's place in the file: its size, chapter, offset and share read (not when it was read).
  auto place = [&](const std::string& name) {
    const std::string l = r.line(name);
    size_t at = 0;
    for (int f = 0; f < 6 && at != std::string::npos; ++f) at = l.find('\t', at + 1);
    return l.substr(0, at);
  };
  const std::string before = place("lang.txt");
  const uint32_t deep = r.reader.shelf().find("lang.txt")->offset;
  TEST_ASSERT_TRUE(deep > 0);
  auto glitch = [&](Reader& visit) {
    visit.setArea(228, 200);
    r.store.hideFromNextList("reader.pos");
    r.store.refuseNextSizes(1);
    r.store.refuseReads("/books/reader.pos");
    visit.enter();
    r.store.refuseReads("");
  };
  {
    Reader visit(r.folder, r.services);
    glitch(visit);
    TEST_ASSERT_TRUE(visit.open("lang.txt"));   // its place not known: at the start
    visit.next();
    visit.close();   // the first save takes the file
    TEST_ASSERT_EQUAL_STRING(before.c_str(), place("lang.txt").c_str());
    TEST_ASSERT_EQUAL_UINT32(deep, visit.shelf().find("lang.txt")->offset);
    TEST_ASSERT_TRUE(visit.open("lang.txt"));   // opened again: at the file's place
    visit.next();
    visit.previous();
    visit.leave();
    TEST_ASSERT_EQUAL_STRING(before.c_str(), place("lang.txt").c_str());
  }
  {
    // At the start again, and read past the file's place in this visit: this visit's place is the book's.
    Reader visit(r.folder, r.services);
    glitch(visit);
    TEST_ASSERT_TRUE(visit.open("lang.txt"));
    visit.next();
    visit.close();
    TEST_ASSERT_TRUE(visit.open("lang.txt"));
    for (int i = 0; i < 4; ++i) visit.next();
    visit.leave();
    TEST_ASSERT_TRUE(visit.shelf().find("lang.txt")->offset > deep);
    TEST_ASSERT_TRUE(place("lang.txt") != before);
  }
  {
    // Saved while the book stays open at its start: the file's place is written, at that save and the later ones,
    // until this visit reads past it; at the next visit the child's place is the place again.
    const std::string now = place("lang.txt");
    Reader visit(r.folder, r.services);
    glitch(visit);
    TEST_ASSERT_TRUE(visit.open("lang.txt"));
    visit.next();
    visit.poll(Reader::kSaveEveryMs * 2);   // the minute's save takes the file
    visit.next();
    visit.leave();
    TEST_ASSERT_EQUAL_STRING(now.c_str(), place("lang.txt").c_str());
    visit.enter();
    TEST_ASSERT_TRUE(visit.open("lang.txt"));
    for (int i = 0; i < 3; ++i) visit.previous();
    visit.leave();
    TEST_ASSERT_TRUE(place("lang.txt") != now);
    // Back where it was, for the rest.
    TEST_ASSERT_TRUE(visit.open("lang.txt"));
    for (int i = 0; i < 3; ++i) visit.next();
    visit.leave();
    TEST_ASSERT_EQUAL_STRING(now.c_str(), place("lang.txt").c_str());
  }
  {
    // Further is by chapter first: a place in a later part of a long text file, at a smaller offset in it.
    r.store.put("/books/dick.txt", prose(600));
    r.reader.enter();
    TEST_ASSERT_TRUE(r.reader.open("dick.txt"));
    TEST_ASSERT_TRUE(r.reader.chapterCount() > 2);
    TEST_ASSERT_TRUE(r.reader.goToChapter(2));
    r.reader.leave();
    const std::string later = place("dick.txt");
    Reader visit(r.folder, r.services);
    glitch(visit);
    TEST_ASSERT_TRUE(visit.open("dick.txt"));
    for (int i = 0; i < 3; ++i) visit.next();
    TEST_ASSERT_TRUE(visit.shelf().find("dick.txt")->offset > 0);
    visit.leave();
    TEST_ASSERT_EQUAL_STRING(later.c_str(), place("dick.txt").c_str());
  }
  const std::string further = place("lang.txt");
  {
    // The first save takes the file and its write is refused: the next save writes this visit's reading, further
    // than the file's, and does not take the file again.
    Reader visit(r.folder, r.services);
    glitch(visit);
    TEST_ASSERT_TRUE(visit.open("lang.txt"));
    for (int i = 0; i < 14; ++i) visit.next();
    r.store.failNextWrite();
    visit.close();
    TEST_ASSERT_EQUAL_STRING(further.c_str(), place("lang.txt").c_str());   // not written yet
    const uint32_t mine = visit.shelf().find("lang.txt")->offset;
    visit.leave();
    TEST_ASSERT_TRUE(r.line("lang.txt").find("\t" + std::to_string(mine) + "\t") != std::string::npos);
    TEST_ASSERT_TRUE(place("lang.txt") != further);
  }
}

// The title of a new EPUB is looked for while the shelf takes a state file found late: the save that marks the
// book sorts the shelf, and the title still goes to that book.
void test_a_title_looked_for_while_the_late_state_file_is_taken_goes_to_its_book() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  r.reader.next();
  r.reader.leave();
  r.store.put("/books/anfang.epub", ziptest::smallEpub(2));   // new, and first on a shelf of books never read
  Reader visit(r.folder, r.services);
  visit.setArea(228, 200);
  r.store.hideFromNextList("reader.pos");
  r.store.refuseNextSizes(1);
  r.store.refuseReads("/books/reader.pos");
  visit.enter();
  r.store.refuseReads("");
  TEST_ASSERT_EQUAL_STRING("anfang.epub", visit.shelf().books()[0].name.c_str());
  visit.poll(1);
  const ShelfBook* book = visit.shelf().find("anfang.epub");
  TEST_ASSERT_TRUE(book->titleKnown);
  TEST_ASSERT_EQUAL_STRING("Ein kleines Buch", book->title.c_str());
  TEST_ASSERT_EQUAL_STRING("lang.txt", visit.shelf().books()[0].name.c_str());   // the file's: read last
  TEST_ASSERT_FALSE(visit.shelf().find("lang.txt")->title.empty());
}

// A chapter whose data stops early but whose directory claims 8 MB (64 parts), then a short one: opening it reads
// the damaged part once and passes over the rest of that chapter without reading, to the next. Many damaged
// chapters in a row are passed a step a pass of the loop, never all in one call.
void test_damaged_chapters_are_passed_over_with_bounded_work_a_call() {
  Rig r;
  ziptest::ZipEntryOptions claims;
  claims.deflate = true;
  claims.directorySize = 8 * 1024 * 1024;
  r.store.put("/books/kaputt-lang.epub", ziptest::epubWithChapters({novel(100 * 1024), "<p>Ende.</p>"}, {claims, {}}));
  r.reader.enter();
  uint64_t before = r.store.bytesRead();
  TEST_ASSERT_TRUE(r.reader.open("kaputt-lang.epub"));
  TEST_ASSERT_FALSE(r.reader.waiting());
  TEST_ASSERT_TRUE(r.reader.skipped());
  TEST_ASSERT_EQUAL_size_t(r.reader.chapterCount() - 1, r.reader.chapter());
  TEST_ASSERT_TRUE_MESSAGE(r.store.bytesRead() - before < 1024 * 1024, std::to_string(r.store.bytesRead() - before).c_str());
  TEST_ASSERT_TRUE(r.services.count("could not be read") <= 2);
  r.reader.close();
  // Parts of pictures only are no damage: the text after them in the same chapter is still found.
  std::string pictures;
  while (pictures.size() < 300 * 1024) pictures += "<div><img src=\"bild.png\" alt=\"\"/></div>\n";
  r.store.put("/books/bilderbuch.epub", ziptest::epubWithChapters({pictures + novel(300 * 1024), "<p>Danach.</p>"}));
  r.reader.leave();
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("bilderbuch.epub"));
  while (r.reader.waiting()) r.poll();
  TEST_ASSERT_TRUE(r.reader.chapter() > 0 && r.reader.chapter() < r.reader.chapterCount() - 1);
  r.reader.close();
  // A hundred damaged chapters (a method the reader does not know), then a good one: a step a pass.
  std::vector<std::string> bodies(100, "<p>kaputt</p>");
  bodies.push_back("<p>Endlich.</p>");
  ziptest::ZipEntryOptions unknown;
  unknown.method = 12;
  std::vector<ziptest::ZipEntryOptions> options(100, unknown);
  options.push_back({});
  r.store.put("/books/hundert.epub", ziptest::epubWithChapters(bodies, options));
  r.reader.leave();
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("hundert.epub"));
  TEST_ASSERT_TRUE(r.reader.waiting());
  int passes = 0;
  while (r.reader.waiting() && passes < 50) {
    r.poll();
    ++passes;
  }
  TEST_ASSERT_TRUE(passes >= 2);
  TEST_ASSERT_FALSE(r.reader.waiting());
  TEST_ASSERT_EQUAL_size_t(100, r.reader.chapter());
  TEST_ASSERT_TRUE(r.reader.skipped());
  // Back into a long chapter whose last parts lie behind the end of its data: each part tried is a new way from
  // the chapter's start, and the ways of one pass share its budget. The bytes a pass reads stay bounded (the
  // chapter is packed without back references, so its bytes on the card are about its XHTML).
  ziptest::ZipEntryOptions literal;
  literal.deflate = true;
  literal.directorySize = 2 * 1024 * 1024;
  r.store.put("/books/rueckwaerts.epub", ziptest::epubWithChapters({novel(1536 * 1024), "<p>Ende.</p>"}, {literal, {}}));
  r.reader.leave();
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("rueckwaerts.epub"));
  const size_t last = r.reader.chapterCount() - 1;
  while (r.reader.waiting()) r.poll();
  TEST_ASSERT_TRUE(r.reader.goToChapter(last));
  while (r.reader.waiting()) r.poll();
  r.reader.previous();
  uint64_t most = 0, total = 0;   // bytes read in the slowest pass, and in all
  int back = 0;
  for (; back < 200 && r.reader.waiting(); ++back) {
    const uint64_t at = r.store.bytesRead();
    r.poll();
    most = std::max(most, r.store.bytesRead() - at);
    total += r.store.bytesRead() - at;
  }
  TEST_ASSERT_FALSE(r.reader.waiting());
  TEST_ASSERT_TRUE(r.reader.chapter() < last - 1);   // a part before the end of the data
  // The budget of a pass, and what its last step goes past it to the end of a part (here 29 KB; 127 KB more
  // when a pass does not take off what its way to a part spent).
  TEST_ASSERT_TRUE_MESSAGE(most <= Reader::kStepBytes + 64 * 1024, std::to_string(most).c_str());
  TEST_ASSERT_TRUE(total / (uint64_t)back <= Reader::kStepBytes);
}

// A book whose place is far into a chapter that ends early (its data stops before the size the directory gives),
// and whose start is pictures only: the place cannot be reached, nor can anything from the start on, and the way
// from the start waits too. The book is closed with the reason, after a bounded number of passes, not tried again
// and again.
void test_a_book_that_cannot_be_read_from_its_place_or_its_start_is_closed() {
  Rig r;
  std::string pictures;
  while (pictures.size() < 900 * 1024) pictures += "<div class=\"bild\"><img src=\"bild.png\" alt=\"\"/></div>\n";
  ziptest::ZipEntryOptions short_;
  short_.deflate = true;
  short_.directorySize = 1536 * 1024;   // the data ends at about 900 KB
  const std::string book = ziptest::epubWithChapters({pictures}, {short_});
  r.store.put("/books/bilder.epub", book);
  r.reader.enter();
  ShelfBook* b = r.reader.shelf().find("bilder.epub");
  TEST_ASSERT_NOT_NULL(b);
  b->titleKnown = true;
  b->chapter = 11;   // the last part
  TEST_ASSERT_TRUE(r.reader.open("bilder.epub"));
  TEST_ASSERT_TRUE(r.reader.waiting());
  int passes = 0;
  while (r.reader.isOpen() && passes < 200) {
    r.poll();
    ++passes;
  }
  TEST_ASSERT_FALSE(r.reader.isOpen());
  TEST_ASSERT_TRUE_MESSAGE(passes < 60, std::to_string(passes).c_str());
  TEST_ASSERT_EQUAL(BookError::NotEpub, r.reader.lastError());
  TEST_ASSERT_TRUE(r.services.logged("Reader: a book could not be opened: "));
  // Damaged chapters that fill a pass, then chapters without text in the next: the book says it cannot be read
  // (the strongest error of the opening), not that it has no text.
  std::vector<std::string> bodies(32, "<p>kaputt</p>");
  ziptest::ZipEntryOptions unknown;
  unknown.method = 12;
  std::vector<ziptest::ZipEntryOptions> options(32, unknown);
  for (int i = 0; i < 4; ++i) bodies.push_back("<p> </p>");
  r.store.put("/books/leer.epub", ziptest::epubWithChapters(bodies, options));
  r.reader.leave();
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("leer.epub"));
  TEST_ASSERT_TRUE(r.reader.waiting());
  for (int i = 0; i < 10 && r.reader.isOpen(); ++i) r.poll();
  TEST_ASSERT_FALSE(r.reader.isOpen());
  TEST_ASSERT_EQUAL(BookError::NotEpub, r.reader.lastError());
  // A book with no text at all still says so.
  r.store.put("/books/nichts.epub", ziptest::epubWithChapters({"<p> </p>", "<p></p>"}));
  r.reader.leave();
  r.reader.enter();
  TEST_ASSERT_FALSE(r.reader.open("nichts.epub"));
  TEST_ASSERT_EQUAL(BookError::Empty, r.reader.lastError());
}

void test_the_place_is_kept_when_the_page_is_left_and_on_another_reader() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  for (int i = 0; i < 5; ++i) r.reader.next();
  const size_t page = r.reader.page();
  const uint16_t read = r.reader.perMille();
  TEST_ASSERT_TRUE(read > 0);
  r.reader.leave();   // a call, the lock, the home key
  TEST_ASSERT_FALSE(r.reader.isOpen());
  {
    Shelf onCard(r.folder, r.services);
    onCard.scan();
    TEST_ASSERT_EQUAL_UINT16(read, onCard.find("lang.txt")->perMille);
    TEST_ASSERT_TRUE(onCard.find("lang.txt")->offset > 0);
  }
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.isOpen());
  TEST_ASSERT_EQUAL_size_t(page, r.reader.page());
  // A device that started again: the place comes from the card.
  Reader fresh(r.folder, r.services);
  fresh.setArea(228, 200);
  fresh.enter();
  TEST_ASSERT_FALSE(fresh.isOpen());
  TEST_ASSERT_TRUE(fresh.open("lang.txt"));
  TEST_ASSERT_EQUAL_size_t(page, fresh.page());
  TEST_ASSERT_EQUAL_STRING("lang.txt", fresh.shelf().books().front().name.c_str());   // read last, first on the shelf
}

void test_the_place_is_saved_every_minute_while_reading() {
  Rig r;
  r.reader.enter();
  r.poll(10);                 // titles found
  r.now += Reader::kSaveEveryMs;
  r.poll();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  r.reader.next();
  r.reader.next();
  r.poll();
  auto savedOffset = [&r]() {
    Shelf onCard(r.folder, r.services);
    onCard.scan();
    return onCard.find("lang.txt")->offset;
  };
  TEST_ASSERT_EQUAL_UINT32(0, savedOffset());   // not at once
  r.now += Reader::kSaveEveryMs;
  r.poll();
  TEST_ASSERT_TRUE(savedOffset() > 0);
}

void test_a_larger_text_keeps_the_place() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("lang.txt"));
  for (int i = 0; i < 6; ++i) r.reader.next();
  const uint32_t at = r.reader.layout().pageStart(r.reader.page());
  const size_t pages = r.reader.layout().pageCount();
  r.reader.setTextSize(2);
  TEST_ASSERT_TRUE(r.reader.layout().pageCount() > pages);
  const uint32_t start = r.reader.layout().pageStart(r.reader.page());
  TEST_ASSERT_TRUE(start <= at);
  if (r.reader.page() + 1 < r.reader.layout().pageCount()) TEST_ASSERT_TRUE(r.reader.layout().pageStart(r.reader.page() + 1) > at);
  TEST_ASSERT_EQUAL_INT(2, r.reader.textSize());
  r.reader.setTextSize(7);
  TEST_ASSERT_EQUAL_INT(2, r.reader.textSize());   // there are three sizes
}

// The small size's lines stand two pixels further apart than its font has them, 22 pixels instead of 20; the
// other sizes keep their fonts' line heights. One long paragraph fills each page with whole lines; 210 pixels hold 10
// lines of 21 but 9 of 22.
void test_the_small_size_has_its_lines_two_pixels_further_apart() {
  Rig r;
  std::string para;
  for (int i = 0; i < 80; ++i) para += "Es war einmal ein armer Holzhacker, der wohnte vor einem grossen Walde. ";
  r.store.put("/books/absatz.txt", para + "\n");
  r.reader.setArea(228, 210);
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("absatz.txt"));
  const int heights[] = {ui::font(ui::FontSize::BookSmall).lineHeight() + 2, ui::font(ui::FontSize::Text).lineHeight(),
                         ui::font(ui::FontSize::BookLarge).lineHeight()};
  TEST_ASSERT_EQUAL_INT(22, heights[0]);
  for (int size = 0; size < 3; ++size) {
    r.reader.setTextSize(size);
    const Layout& l = r.reader.layout();
    TEST_ASSERT_TRUE(l.pageCount() > 2);
    TEST_ASSERT_EQUAL_size_t(210 / heights[size], l.endLine(1) - l.firstLine(1));
  }
}

void test_school_time_closes_the_book_and_refuses_one() {
  Rig r;
  r.reader.enter();
  TEST_ASSERT_TRUE(r.reader.open("kurz.txt"));
  r.services.c.schoolTime = true;
  r.poll();
  TEST_ASSERT_FALSE(r.reader.isOpen());
  TEST_ASSERT_TRUE(r.reader.schoolTime());
  TEST_ASSERT_TRUE(r.services.logged("Reader: school time began"));
  TEST_ASSERT_FALSE(r.reader.open("kurz.txt"));
  // Leaving and coming back during school time does not open it again; after school it can be opened.
  r.reader.leave();
  r.reader.enter();
  TEST_ASSERT_FALSE(r.reader.isOpen());
  r.services.c.schoolTime = false;
  r.poll();
  TEST_ASSERT_TRUE(r.reader.open("kurz.txt"));
}

void test_books_that_cannot_be_read_say_why_and_leave_the_shelf() {
  Rig r;
  r.store.put("/books/geschuetzt.epub", ziptest::smallEpub(1, true, "META-INF/rights.xml", "<rights/>"));
  r.store.put("/books/leer.txt", "\n\n   \n");
  r.reader.enter();
  TEST_ASSERT_FALSE(r.reader.open("kaputt.epub"));
  TEST_ASSERT_EQUAL(BookError::NotEpub, r.reader.lastError());
  TEST_ASSERT_FALSE(r.reader.open("geschuetzt.epub"));
  TEST_ASSERT_EQUAL(BookError::Protected, r.reader.lastError());
  TEST_ASSERT_FALSE(r.reader.open("leer.txt"));
  TEST_ASSERT_EQUAL(BookError::Empty, r.reader.lastError());
  TEST_ASSERT_FALSE(r.reader.isOpen());
  TEST_ASSERT_FALSE(r.reader.open("fehlt.txt"));
  // A good book after a bad one opens, and the error is gone: the counter-check.
  TEST_ASSERT_TRUE(r.reader.open("kurz.txt"));
  TEST_ASSERT_EQUAL(BookError::None, r.reader.lastError());
  // A card that fails while a book is opened.
  r.reader.close();
  r.store.failNextReads(100);
  TEST_ASSERT_FALSE(r.reader.open("lang.txt"));
  TEST_ASSERT_EQUAL(BookError::Unreadable, r.reader.lastError());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_the_books_folder_takes_unicode_names_but_never_a_path);
  RUN_TEST(test_a_unicode_folder_reads_and_lists_such_names);
  RUN_TEST(test_the_shelf_lists_books_only_and_sorts_by_title);
  RUN_TEST(test_titles_are_found_one_a_pass_and_kept);
  RUN_TEST(test_a_replaced_file_forgets_its_place);
  RUN_TEST(test_a_damaged_state_file_is_ignored);
  RUN_TEST(test_a_state_file_that_cannot_be_read_is_never_written_over);
  RUN_TEST(test_a_short_listing_costs_no_place);
  RUN_TEST(test_a_state_file_the_card_hides_at_a_start_is_asked_for_again_before_it_is_written);
  RUN_TEST(test_a_state_file_that_never_reads_is_written_anew_after_some_visits);
  RUN_TEST(test_a_refused_save_loses_nothing_while_the_device_runs);
  RUN_TEST(test_an_epub_is_marked_on_the_card_before_it_is_opened_for_its_title);
  RUN_TEST(test_a_long_text_file_is_read_in_parts_that_lose_nothing);
  RUN_TEST(test_a_long_utf16_text_file_is_read_in_parts_that_lose_nothing);
  RUN_TEST(test_pages_turn_through_the_chapters_of_an_epub);
  RUN_TEST(test_going_back_into_a_chapter_shows_its_last_page);
  RUN_TEST(test_a_chapter_that_cannot_be_read_is_passed_over_with_a_notice);
  RUN_TEST(test_the_progress_counts_the_chapters_before_and_rises_in_every_chapter);
  RUN_TEST(test_a_novel_in_one_file_reads_through_in_parts);
  RUN_TEST(test_a_place_far_into_a_long_chapter_is_reached_over_several_passes);
  RUN_TEST(test_a_book_that_cannot_be_read_from_its_place_or_its_start_is_closed);
  RUN_TEST(test_damaged_chapters_are_passed_over_with_bounded_work_a_call);
  RUN_TEST(test_the_reader_says_when_it_runs_and_the_room_on_the_stack);
  RUN_TEST(test_books_with_the_same_title_say_their_file_names);
  RUN_TEST(test_a_place_the_late_state_file_has_further_on_is_kept);
  RUN_TEST(test_a_title_looked_for_while_the_late_state_file_is_taken_goes_to_its_book);
  RUN_TEST(test_the_place_is_kept_when_the_page_is_left_and_on_another_reader);
  RUN_TEST(test_the_place_is_saved_every_minute_while_reading);
  RUN_TEST(test_a_larger_text_keeps_the_place);
  RUN_TEST(test_the_small_size_has_its_lines_two_pixels_further_apart);
  RUN_TEST(test_school_time_closes_the_book_and_refuses_one);
  RUN_TEST(test_books_that_cannot_be_read_say_why_and_leave_the_shelf);
  return UNITY_END();
}
