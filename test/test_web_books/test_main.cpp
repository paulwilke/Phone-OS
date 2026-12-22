// The books of the reader over the parents' page (D-84): a book sent in pieces arrives whole or not at all, only
// in /books/, only under a book's name, with the space checked first; a lost answer is resumed, a damaged book is
// not kept, a failing card leaves the books as they were; a book is deleted only there. Each rule has its
// counter-check: the attempt that would break it, and what the card holds afterwards.
// allow-non-english: the names of German books.

#include <unity.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <app/AppCore.h>
#include <app/Crc32.h>
#include <app/SafePath.h>
#include <app/WifiController.h>
#include <BoardStorageRigs.h>
#include <fakes/FakeClock.h>
#include <fakes/FakeConfigStore.h>
#include <fakes/FakeEventLog.h>
#include <fakes/FakeGnss.h>
#include <fakes/FakeHaptic.h>
#include <fakes/FakeModem.h>
#include <fakes/FakePower.h>
#include <fakes/FakeWifi.h>
#include <i18n/Translator.h>
#include <web/WebApi.h>

namespace {

struct StubAssets : WebAssets {
  const char* indexHtml(size_t& n) override {
    static const char page[] = "<html></html>";
    n = sizeof(page) - 1;
    return page;
  }
};
struct StubHost : WebHost {
  void requestRestart() override {}
  void requestWifiOff() override {}
};
uint32_t rnd() { return 1; }

const char* kAuth = "Basic cGFyZW50OnRlc3QtcGFzc3dvcmQtMQ==";  // "parent:test-password-1"
const char* kSecrets = "web_password = \"test-password-1\"\n";

struct Fixture {
  FakeClock clock;
  FakePower power{&clock};
  FakeModem modem{clock};
  FakeGnss gnss{power, clock};
  FakeHaptic haptic{clock};
  FakeEventLog log{&clock};
  i18n::Translator translator;
  FakeWifi fw;
  FakeConfigStore store;
  StubAssets assets;
  StubHost host;
  AppCore app;
  WebApi api;
  http::Response res;
  std::string body;

  Fixture() : app{clock, power, modem, gnss, haptic, log, translator, Profile{}}, api{store, assets, host, app, translator} {
    app.setWifi(fw, rnd);
    clock.advanceSeconds(100);
    store.put("/config/secrets.toml", kSecrets);
  }
  int call(const char* method, const std::string& path, const std::string& b, const char* auth = kAuth, bool csrf = true) {
    http::Request r{};
    strncpy(r.method, method, sizeof(r.method) - 1);
    const size_t q = path.find('?');
    strncpy(r.path, path.substr(0, q).c_str(), sizeof(r.path) - 1);
    if (q != std::string::npos) strncpy(r.query, path.substr(q + 1).c_str(), sizeof(r.query) - 1);
    if (auth) strncpy(r.authorization, auth, sizeof(r.authorization) - 1);
    if (csrf) strcpy(r.custom, "1");
    r.body = b.data();
    r.contentLength = b.size();
    res = http::Response{};
    api.handle(r, res, 1000);
    body.assign(res.body ? res.body : "", res.length);
    return res.status;
  }
  bool has(const char* needle) const { return body.find(needle) != std::string::npos; }
  // The number after "<key>": in the last answer.
  long long number(const char* key) const {
    const size_t at = body.find(std::string("\"") + key + "\":");
    return at == std::string::npos ? -1 : atoll(body.c_str() + at + strlen(key) + 3);
  }
  int start(const std::string& name, size_t size) {
    return call("POST", "/api/books/start?size=" + std::to_string(size), name);
  }
  int part(long long id, size_t at, const std::string& data, const std::string& crc = "") {
    std::string path = "/api/books/part?id=" + std::to_string(id) + "&at=" + std::to_string(at);
    if (!crc.empty()) path += "&crc=" + crc;
    return call("PUT", path, data);
  }
  // A whole book the way the page sends it: start, then pieces of 8192 bytes, the CRC-32 on the last one.
  int send(const std::string& name, const std::string& book) {
    if (start(name, book.size()) != 200) return res.status;
    const long long id = number("id");
    for (size_t at = 0; at < book.size(); at += 8192) {
      const std::string piece = book.substr(at, 8192);
      const bool last = at + piece.size() == book.size();
      if (part(id, at, piece, last ? crcOf(book) : "") != 200) return res.status;
    }
    return res.status;
  }
  std::string file(const std::string& path) {
    std::string out;
    store.read(path, out, 1 << 20);
    return out;
  }
  static std::string crcOf(const std::string& data) {
    char hex[9];
    snprintf(hex, sizeof(hex), "%08x", (unsigned)checksum::crc32(reinterpret_cast<const uint8_t*>(data.data()), data.size()));
    return hex;
  }
};

// A binary book of `size` bytes: every byte value, NUL among them.
std::string book(size_t size, int seed = 7) {
  std::string b(size, '\0');
  for (size_t i = 0; i < size; ++i) b[i] = (char)((i * 31 + (size_t)seed) & 0xFF);
  return b;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_a_book_arrives_in_pieces_and_gets_its_name() {
  Fixture f;
  const std::string b = book(20000);
  TEST_ASSERT_EQUAL(200, f.start("Max und Moritz.epub", b.size()));
  const long long id = f.number("id");
  TEST_ASSERT_TRUE(id > 0);
  TEST_ASSERT_EQUAL(200, f.part(id, 0, b.substr(0, 8192)));
  TEST_ASSERT_EQUAL(8192, f.number("received"));
  TEST_ASSERT_FALSE(f.has("\"done\""));
  TEST_ASSERT_EQUAL(-1, f.store.fileSize("/books/Max und Moritz.epub"));  // not on the shelf before the end
  TEST_ASSERT_EQUAL(200, f.part(id, 8192, b.substr(8192, 8192)));
  TEST_ASSERT_EQUAL(200, f.part(id, 16384, b.substr(16384), Fixture::crcOf(b)));
  TEST_ASSERT_TRUE(f.has("\"done\":true"));
  TEST_ASSERT_TRUE(f.file("/books/Max und Moritz.epub") == b);
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(web::BookUpload::kScratch));
  TEST_ASSERT_TRUE(f.log.contains("WEB: book /books/Max und Moritz.epub added (20000 bytes)"));
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/books", ""));
  TEST_ASSERT_TRUE(f.has("{\"name\":\"Max und Moritz.epub\",\"size\":20000}"));
}

void test_a_name_with_umlauts_and_blanks_is_taken() {
  Fixture f;
  TEST_ASSERT_EQUAL(200, f.send("Erlk\xC3\xB6nig und Zauberlehrling.TXT", "Wer reitet so spaet\n"));
  TEST_ASSERT_TRUE(f.file("/books/Erlk\xC3\xB6nig und Zauberlehrling.TXT") == "Wer reitet so spaet\n");
}

// A name is a book's file name and never a path: nothing is written anywhere for any of these.
void test_names_that_are_paths_or_not_books_are_refused() {
  Fixture f;
  const std::vector<std::string> names = {
      "../config/secrets.toml", "../x.txt", "..", "a/b.txt", "/books/a.txt", "a\\b.txt", "a:b.txt", "a*.txt",
      "a?.epub", "a\"b.txt", "a<b>.txt", "a|b.txt", ".txt", ".hidden.txt", "book.txt ", "book.txt.", "x.toml",
      "reader.pos", "upload.part", "book.tmp", "book", "", std::string("a\0b.txt", 7), "a\nb.txt",
      "\xC3.txt", "\xC0\xAE\xC0\xAE.txt", std::string(117, 'a') + ".epub", std::string(116, 'a') + ".txt" + "x"};
  for (const std::string& n : names) {
    TEST_ASSERT_EQUAL_MESSAGE(400, f.start(n, 10), n.c_str());
    TEST_ASSERT_TRUE_MESSAGE(f.has("Not a book name"), n.c_str());
    TEST_ASSERT_EQUAL_MESSAGE(400, f.call("POST", "/api/books/delete", n), n.c_str());
  }
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(web::BookUpload::kScratch));
  TEST_ASSERT_TRUE(f.file("/config/secrets.toml") == kSecrets);
  // the longest name that is still a name: 120 bytes
  TEST_ASSERT_EQUAL(200, f.send(std::string(116, 'a') + ".txt", "x"));
}

void test_the_space_is_checked_before_anything_is_written() {
  Fixture f;
  f.store.setFreeBytes(web::BookUpload::kReserve + 5000);
  TEST_ASSERT_EQUAL(507, f.start("big.epub", 6000));
  TEST_ASSERT_EQUAL(web::BookUpload::kReserve + 5000, f.number("free"));
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(web::BookUpload::kScratch));
  TEST_ASSERT_EQUAL(200, f.send("small.epub", book(5000)));  // what fits is taken
}

void test_sizes_out_of_range_are_refused() {
  Fixture f;
  TEST_ASSERT_EQUAL(400, f.start("a.txt", 0));
  TEST_ASSERT_EQUAL(400, f.start("a.txt", web::BookUpload::kMaxBook + 1));
  TEST_ASSERT_EQUAL(400, f.call("POST", "/api/books/start?size=12x", "a.txt"));
  TEST_ASSERT_EQUAL(400, f.call("POST", "/api/books/start", "a.txt"));
  TEST_ASSERT_EQUAL(200, f.start("a.txt", 10));
  const long long id = f.number("id");
  TEST_ASSERT_EQUAL(400, f.part(id, 0, "more than ten bytes", "00000000"));  // past the size
  TEST_ASSERT_EQUAL(400, f.part(id, 0, ""));                                 // an empty piece
  TEST_ASSERT_EQUAL(400, f.call("PUT", "/api/books/part?id=" + std::to_string(id) + "&at=-1", "x"));
  TEST_ASSERT_EQUAL(400, f.part(id, 0, "0123456789", "xyz"));  // a CRC that is not hexadecimal
  TEST_ASSERT_EQUAL(200, f.part(id, 0, "0123456789", Fixture::crcOf("0123456789")));
}

// The page lost an answer and sends the same piece again: the device says what it has, nothing is doubled.
void test_a_lost_answer_is_resumed_from_what_arrived() {
  Fixture f;
  const std::string b = book(10000);
  TEST_ASSERT_EQUAL(200, f.start("a.epub", b.size()));
  const long long id = f.number("id");
  TEST_ASSERT_EQUAL(200, f.part(id, 0, b.substr(0, 8192)));
  TEST_ASSERT_EQUAL(409, f.part(id, 0, b.substr(0, 8192)));
  TEST_ASSERT_EQUAL(8192, f.number("received"));
  TEST_ASSERT_EQUAL(409, f.part(id, 9000, b.substr(9000), Fixture::crcOf(b)));  // a gap is refused too
  TEST_ASSERT_EQUAL(200, f.part(id, 8192, b.substr(8192), Fixture::crcOf(b)));
  TEST_ASSERT_TRUE(f.file("/books/a.epub") == b);
}

void test_a_damaged_book_is_not_kept() {
  Fixture f;
  f.store.put("/books/a.epub", "the old one");
  const std::string b = book(9000);
  TEST_ASSERT_EQUAL(200, f.start("a.epub", b.size()));
  long long id = f.number("id");
  TEST_ASSERT_EQUAL(200, f.part(id, 0, b.substr(0, 8192)));
  // the last piece without its CRC-32: refused before anything is added, so it can come again
  TEST_ASSERT_EQUAL(400, f.part(id, 8192, b.substr(8192)));
  TEST_ASSERT_EQUAL(8192, f.store.fileSize(web::BookUpload::kScratch));
  // a CRC-32 that does not agree: the book is not kept, the old one stays, the scratch file is gone
  TEST_ASSERT_EQUAL(422, f.part(id, 8192, b.substr(8192), "deadbeef"));
  TEST_ASSERT_TRUE(f.file("/books/a.epub") == "the old one");
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(web::BookUpload::kScratch));
  TEST_ASSERT_EQUAL(409, f.part(id, 8192, b.substr(8192), Fixture::crcOf(b)));  // that upload is over
  // sent again, it replaces the old one
  TEST_ASSERT_EQUAL(200, f.send("a.epub", b));
  TEST_ASSERT_TRUE(f.file("/books/a.epub") == b);
}

void test_a_new_upload_drops_the_unfinished_one() {
  Fixture f;
  TEST_ASSERT_EQUAL(200, f.start("first.txt", 20000));
  const long long first = f.number("id");
  TEST_ASSERT_EQUAL(200, f.part(first, 0, book(8192)));
  TEST_ASSERT_EQUAL(200, f.start("second.txt", 5));
  const long long second = f.number("id");
  TEST_ASSERT_TRUE(second != first);
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(web::BookUpload::kScratch));  // the first one's bytes are gone
  TEST_ASSERT_EQUAL(409, f.part(first, 8192, book(8192)));
  TEST_ASSERT_EQUAL(200, f.part(second, 0, "hello", Fixture::crcOf("hello")));
  TEST_ASSERT_TRUE(f.file("/books/second.txt") == "hello");
  TEST_ASSERT_EQUAL(-1, f.store.fileSize("/books/first.txt"));
}

void test_a_failing_card_leaves_the_books_as_they_were() {
  Fixture f;
  f.store.put("/books/a.txt", "the old one");
  // a piece the card does not take: the upload is over and leaves nothing behind
  TEST_ASSERT_EQUAL(200, f.start("a.txt", 20000));
  const long long id = f.number("id");
  f.store.failNextWrite();
  TEST_ASSERT_EQUAL(500, f.part(id, 0, book(8192)));
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(web::BookUpload::kScratch));
  TEST_ASSERT_EQUAL(409, f.part(id, 0, book(8192)));
  TEST_ASSERT_TRUE(f.file("/books/a.txt") == "the old one");
  // the name cannot be given: the old book stays and so does nothing else
  f.store.failRenames(true);
  TEST_ASSERT_EQUAL(500, f.send("a.txt", "the new one"));
  TEST_ASSERT_TRUE(f.file("/books/a.txt") == "the old one");
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(web::BookUpload::kScratch));
  TEST_ASSERT_FALSE(f.log.contains("WEB: book /books/a.txt added"));
}

void test_a_book_is_deleted_only_in_the_books_folder() {
  Fixture f;
  f.store.put("/books/a.txt", "a book");
  f.store.put("/config/a.txt", "not a book");
  f.store.put("/a.txt", "not a book either");
  TEST_ASSERT_EQUAL(200, f.call("POST", "/api/books/delete", "a.txt"));
  TEST_ASSERT_EQUAL(-1, f.store.fileSize("/books/a.txt"));
  TEST_ASSERT_TRUE(f.file("/config/a.txt") == "not a book" && f.file("/a.txt") == "not a book either");
  TEST_ASSERT_TRUE(f.log.contains("WEB: book /books/a.txt deleted"));
  TEST_ASSERT_EQUAL(404, f.call("POST", "/api/books/delete", "a.txt"));
  f.store.put("/books/reader.pos", "places");
  TEST_ASSERT_EQUAL(400, f.call("POST", "/api/books/delete", "reader.pos"));  // the reader's own file is no book
  TEST_ASSERT_TRUE(f.file("/books/reader.pos") == "places");
  f.store.put("/books/b.txt", "b");
  f.store.failRemoves(true);
  TEST_ASSERT_EQUAL(500, f.call("POST", "/api/books/delete", "b.txt"));
  TEST_ASSERT_TRUE(f.file("/books/b.txt") == "b");
}

void test_the_list_shows_only_books_sorted() {
  Fixture f;
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/books", ""));  // no folder yet: no books
  TEST_ASSERT_TRUE(f.has("\"books\":[],\"complete\":true"));
  f.store.setFreeBytes(123456789);
  f.store.put("/books/reader.pos", "x");
  f.store.put("/books/upload.part", "x");
  f.store.put("/books/sub/c.txt", "x");
  f.store.put("/books/notes.md", "x");
  f.store.put("/books/b.TXT", "bb");
  f.store.put("/books/a.epub", "aaa");
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/books", ""));
  // the stale upload.part is no book, and its byte counts as free (test_a_stale_scratch_file_counts_as_free)
  TEST_ASSERT_EQUAL_STRING(
      "{\"free\":123456790,\"max\":33554432,\"books\":[{\"name\":\"a.epub\",\"size\":3},{\"name\":\"b.TXT\",\"size\":2}],"
      "\"complete\":true}",
      f.body.c_str());
  // more books than one answer holds: the first ones, and the answer says it is not all
  for (int i = 0; i < 120; ++i) f.store.put("/books/" + std::string(100, 'x') + std::to_string(1000 + i) + ".epub", "x");
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/books", ""));
  TEST_ASSERT_TRUE(f.has("\"complete\":false}"));
  TEST_ASSERT_TRUE(f.body.size() < WebApi::kResponseMax);
}

// Every byte that is not a letter or a digit as %XX, as the page's encodeURIComponent does with the bytes of UTF-8.
std::string urlEncoded(const std::string& s) {
  std::string out;
  for (unsigned char c : s) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      out += (char)c;
    } else {
      char hex[4];
      snprintf(hex, sizeof(hex), "%%%02X", c);
      out += hex;
    }
  }
  return out;
}

// A book with the longest name the books folder takes, all of it letters of two bytes, goes through the Files tab:
// listed, fetched and deleted with its path percent-encoded (each byte three characters in the query). So does
// the leftover a Mac writes next to it, two bytes longer.
void test_a_book_with_the_longest_name_works_in_the_files_tab() {
  Fixture f;
  std::string name;
  while (name.size() + 2 + 4 <= safepath::kMaxBookName) name += "\xC4\x8C";   // Č, 58 of them
  name += ".txt";
  TEST_ASSERT_EQUAL_size_t(safepath::kMaxBookName, name.size());
  const std::string path = "/books/" + name;
  TEST_ASSERT_TRUE(safepath::valid(path.c_str()));
  f.store.put(path, "Es war einmal.");
  const std::string leftover = "/books/._" + name;
  f.store.put(leftover, "apple double");
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/files?path=" + urlEncoded("/books"), ""));
  TEST_ASSERT_TRUE(f.has(name.c_str()));
  TEST_ASSERT_TRUE(f.has(("\"._" + name).c_str()));
  TEST_ASSERT_EQUAL(200, f.call("DELETE", "/api/file?path=" + urlEncoded(leftover), ""));
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(leftover));
  TEST_ASSERT_TRUE(f.log.contains("WEB: file " + leftover + " deleted"));
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/file?path=" + urlEncoded(path), ""));
  TEST_ASSERT_EQUAL_STRING("Es war einmal.", f.body.c_str());
  TEST_ASSERT_EQUAL(200, f.call("DELETE", "/api/file?path=" + urlEncoded(path), ""));
  TEST_ASSERT_EQUAL(-1, f.store.fileSize(path));
  TEST_ASSERT_TRUE(f.log.contains("WEB: file " + path + " deleted"));
}

// The names in an answer of /api/files, and the name its "next" gives ("" when there is none).
std::vector<std::string> namesIn(const std::string& body) {
  std::vector<std::string> names;
  for (size_t at = 0; (at = body.find("\"name\":\"", at)) != std::string::npos;) {
    at += 8;
    names.push_back(body.substr(at, body.find('"', at) - at));
  }
  return names;
}
std::string nextIn(const std::string& body) {
  const size_t at = body.find("\"next\":\"");
  if (at == std::string::npos) return "";
  return body.substr(at + 8, body.find('"', at + 8) - at - 8);
}

// A folder whose list does not fit one answer comes in pieces: each answer fits and names its last entry, and the
// pieces after those names together have every file once, sorted by name without regard to case. A name too
// long for any path is refused.
void test_a_long_folder_list_comes_in_pieces() {
  Fixture f;
  for (int i = 0; i < 300; ++i)
    f.store.put("/books/" + std::string(100, i % 2 ? 'B' : 'b') + std::to_string(1999 - i) + ".epub", "x");
  f.store.reverseLists(true);   // the card's order is not the names' order
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/files?path=%2Fbooks", ""));
  TEST_ASSERT_TRUE(f.has("\"next\":"));   // the counter-check: one answer does not hold them
  std::vector<std::string> seen;
  std::string after;
  int answers = 0;
  do {
    TEST_ASSERT_EQUAL(200, f.call("GET", "/api/files?path=%2Fbooks" + (answers ? "&after=" + urlEncoded(after) : ""), ""));
    ++answers;
    TEST_ASSERT_TRUE(f.body.size() < WebApi::kResponseMax);
    const std::vector<std::string> names = namesIn(f.body);
    seen.insert(seen.end(), names.begin(), names.end());
    after = nextIn(f.body);
    TEST_ASSERT_TRUE(after.empty() || after == names.back());
  } while (!after.empty() && answers < 100);
  TEST_ASSERT_TRUE(answers >= 3);
  TEST_ASSERT_EQUAL_size_t(300, seen.size());
  for (size_t k = 1; k < seen.size(); ++k)   // in order, B and b alike: 1700 before 1701
    TEST_ASSERT_TRUE_MESSAGE(seen[k - 1].substr(100) < seen[k].substr(100), seen[k].c_str());
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/files?path=%2Fbooks&after=zzz", ""));
  TEST_ASSERT_TRUE(f.has("\"entries\":[]}"));
  TEST_ASSERT_EQUAL(400, f.call("GET", "/api/files?path=%2Fbooks&after=" + std::string(200, 'a'), ""));
}

// A file deleted between two pieces, the way another window of the page or the Books tab does, moves no other file
// out of its piece: the rest of the folder is listed once, every file.
void test_a_file_deleted_between_two_pieces_hides_no_other() {
  Fixture f;
  std::vector<std::string> all;
  for (int i = 0; i < 200; ++i) {
    all.push_back(std::string(100, 'b') + std::to_string(1000 + i) + ".epub");
    f.store.put("/books/" + all.back(), "x");
  }
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/files?path=%2Fbooks", ""));
  std::vector<std::string> seen = namesIn(f.body);
  std::string after = nextIn(f.body);
  TEST_ASSERT_FALSE(after.empty());
  TEST_ASSERT_EQUAL(200, f.call("POST", "/api/books/delete", all[0]));   // the first book, already listed
  for (int answers = 0; !after.empty() && answers < 100; ++answers) {
    TEST_ASSERT_EQUAL(200, f.call("GET", "/api/files?path=%2Fbooks&after=" + urlEncoded(after), ""));
    const std::vector<std::string> names = namesIn(f.body);
    seen.insert(seen.end(), names.begin(), names.end());
    after = nextIn(f.body);
  }
  TEST_ASSERT_EQUAL_size_t(200, seen.size());
  TEST_ASSERT_TRUE(seen == all);
}

// What a Mac leaves next to each book it copies ("._" and the book's name) is listed in the Files tab and can be
// deleted there; it is never a book: not in the books list, and no upload may take such a name.
void test_mac_leftovers_in_the_books_folder_are_seen_and_removed_but_never_books() {
  Fixture f;
  f.store.put("/books/Grimm.epub", "book");
  f.store.put("/books/._Grimm.epub", "apple double");
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/files?path=%2Fbooks", ""));
  TEST_ASSERT_TRUE(f.has("\"name\":\"._Grimm.epub\""));
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/books", ""));
  TEST_ASSERT_FALSE(f.has("._Grimm"));
  TEST_ASSERT_EQUAL(400, f.start("._Neu.epub", 5));
  TEST_ASSERT_EQUAL(200, f.call("DELETE", "/api/file?path=" + urlEncoded("/books/._Grimm.epub"), ""));
  TEST_ASSERT_EQUAL(-1, f.store.fileSize("/books/._Grimm.epub"));
  TEST_ASSERT_TRUE(f.file("/books/Grimm.epub") == "book");
}

// The routes keep the rules of every other route: the password, and the header that a foreign page cannot send.
// The answer to the last piece got lost after the book was in place: the same piece again is "done", logged once,
// and nothing changes on the card. A different piece, or one after a new upload began, is no upload.
void test_the_last_piece_again_after_a_lost_answer_is_done() {
  Fixture f;
  const std::string b = book(5000);   // one piece, as every book of 8 KB or less
  TEST_ASSERT_EQUAL(200, f.start("small.txt", b.size()));
  const long long id = f.number("id");
  TEST_ASSERT_EQUAL(200, f.part(id, 0, b, Fixture::crcOf(b)));
  TEST_ASSERT_EQUAL(200, f.part(id, 0, b, Fixture::crcOf(b)));   // the answer was lost: the page sends it again
  TEST_ASSERT_TRUE(f.has("\"done\":true"));
  TEST_ASSERT_EQUAL(5000, f.number("received"));
  TEST_ASSERT_TRUE(f.file("/books/small.txt") == b);
  const std::vector<std::string> lines = f.log.lines();
  TEST_ASSERT_EQUAL(1, (int)std::count_if(lines.begin(), lines.end(), [](const std::string& l) {
                      return l.find("WEB: book /books/small.txt added") != std::string::npos;
                    }));
  TEST_ASSERT_EQUAL(409, f.part(id, 0, b, "deadbeef"));          // another CRC-32 is not that piece
  TEST_ASSERT_EQUAL(409, f.part(id + 1, 0, b, Fixture::crcOf(b)));
  // the book deleted meanwhile: the piece again is no longer "done"
  TEST_ASSERT_EQUAL(200, f.call("POST", "/api/books/delete", "small.txt"));
  TEST_ASSERT_EQUAL(409, f.part(id, 0, b, Fixture::crcOf(b)));
  // a new upload ends it too, even one that fails
  TEST_ASSERT_EQUAL(200, f.start("again.txt", b.size()));
  const long long again = f.number("id");
  TEST_ASSERT_EQUAL(200, f.part(again, 0, b, Fixture::crcOf(b)));
  TEST_ASSERT_EQUAL(200, f.start("third.txt", b.size()));   // the same size: only the start tells them apart
  TEST_ASSERT_EQUAL(422, f.part(f.number("id"), 0, b, "deadbeef"));
  TEST_ASSERT_EQUAL(409, f.part(again, 0, b, Fixture::crcOf(b)));
}

// A book deleted while another one is being sent: the upload goes on under its own name, the log names the
// deleted one.
void test_a_delete_during_an_upload_leaves_the_upload_alone() {
  Fixture f;
  f.store.put("/books/Old.txt", "old");
  const std::string b = book(10000);
  TEST_ASSERT_EQUAL(200, f.start("Grimm.epub", b.size()));
  const long long id = f.number("id");
  TEST_ASSERT_EQUAL(200, f.part(id, 0, b.substr(0, 8192)));
  TEST_ASSERT_EQUAL(200, f.call("POST", "/api/books/delete", "Old.txt"));
  TEST_ASSERT_TRUE(f.log.contains("WEB: book /books/Old.txt deleted"));
  TEST_ASSERT_EQUAL(200, f.part(id, 8192, b.substr(8192), Fixture::crcOf(b)));
  TEST_ASSERT_TRUE(f.file("/books/Grimm.epub") == b);
  TEST_ASSERT_EQUAL(-1, f.store.fileSize("/books/Old.txt"));
  TEST_ASSERT_TRUE(f.log.contains("WEB: book /books/Grimm.epub added (10000 bytes)"));
}

// The scratch file of an upload that never finished (a restart, a page that was closed) is space the next
// upload gets back, so the page counts it as free.
void test_a_stale_scratch_file_counts_as_free() {
  Fixture f;
  f.store.setFreeBytes(1000000);
  f.store.put(web::BookUpload::kScratch, std::string(300000, 'x'));
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/books", ""));
  TEST_ASSERT_EQUAL(1300000, f.number("free"));
  TEST_ASSERT_EQUAL(200, f.start("a.txt", 20000));   // while an upload goes on, its file is not free
  TEST_ASSERT_EQUAL(200, f.part(f.number("id"), 0, book(8192)));
  TEST_ASSERT_EQUAL(200, f.call("GET", "/api/books", ""));
  TEST_ASSERT_EQUAL(1000000 - 8192, f.number("free"));   // what the card has left, the piece written
}

// Replacing a book on the real card store: a card that refuses the rename, and a power loss at every step, keep
// a whole book under the name, the old one or the new one.
void test_replacing_a_book_on_the_card_never_loses_both() {
  const std::string b = book(10000);
  const auto sendAll = [&](web::BookUpload& up) {
    uint32_t id = 0;
    if (up.start("a.txt", b.size(), id) != web::BookUpload::Result::Ok) return web::BookUpload::Result::WriteFailed;
    up.part(id, 0, b.substr(0, 8192), false, 0);
    return up.part(id, 8192, b.substr(8192), true, checksum::crc32(reinterpret_cast<const uint8_t*>(b.data()), b.size()));
  };
  {
    SdStack s;
    s.volume.put("/books/a.txt", "the old one");
    board::SdConfigStore store(s.card);
    web::BookUpload up(store);
    s.volume.failRenamesAfter(1, 2);   // the old one is set aside, the new one is refused twice
    TEST_ASSERT_TRUE(sendAll(up) == web::BookUpload::Result::WriteFailed);
    TEST_ASSERT_EQUAL_STRING("the old one", s.volume.file("/books/a.txt").c_str());
  }
  {
    SdStack s;
    s.volume.put("/books/a.txt", "the old one");
    board::SdConfigStore store(s.card);
    web::BookUpload up(store);
    s.volume.failRenamesAfter(1, 1);   // refused once, then taken
    TEST_ASSERT_TRUE(sendAll(up) == web::BookUpload::Result::Done);
    TEST_ASSERT_TRUE(s.volume.file("/books/a.txt") == b);
  }
  for (int steps = 0; steps <= 6; ++steps) {
    SdStack s;
    s.volume.put("/books/a.txt", "the old one");
    {
      board::SdConfigStore store(s.card);
      web::BookUpload up(store);
      s.volume.loseCardAfter(steps);
      sendAll(up);
    }
    s.volume.powerBack();
    s.card.begin(s.bootLog);
    board::SdConfigStore restarted(s.card);
    restarted.recover();
    const std::string now = s.volume.file("/books/a.txt");
    TEST_ASSERT_TRUE_MESSAGE(now == "the old one" || now == b, std::to_string(steps).c_str());
  }
}

// The card refuses every rename after the old book was set aside, the way back too: the book is not on the books
// list while the card refuses, and back on it at the next list once the card answers, after a remount too, without
// a restart.
void test_a_book_the_card_would_not_let_back_is_on_the_list_again_without_a_restart() {
  const std::string b = book(10000);
  SdStack s;
  s.volume.put("/books/a.txt", "the old one");
  board::SdConfigStore store(s.card);
  web::BookUpload up(store);
  s.volume.failRenamesAfter(1);
  uint32_t id = 0;
  TEST_ASSERT_TRUE(up.start("a.txt", b.size(), id) == web::BookUpload::Result::Ok);
  up.part(id, 0, b.substr(0, 8192), false, 0);
  TEST_ASSERT_TRUE(up.part(id, 8192, b.substr(8192), true, checksum::crc32(reinterpret_cast<const uint8_t*>(b.data()), b.size())) ==
                   web::BookUpload::Result::WriteFailed);
  std::vector<FileEntry> books;
  TEST_ASSERT_TRUE(up.list(books));
  TEST_ASSERT_EQUAL_size_t(0, books.size());   // still refused
  s.volume.failRenames(false);
  TEST_ASSERT_TRUE(s.card.begin(s.bootLog));
  TEST_ASSERT_TRUE(up.list(books));
  TEST_ASSERT_EQUAL_size_t(1, books.size());
  TEST_ASSERT_EQUAL_STRING("a.txt", books[0].name.c_str());
  TEST_ASSERT_EQUAL_STRING("the old one", s.volume.file("/books/a.txt").c_str());
}

void test_the_book_routes_need_the_password_and_the_header() {
  Fixture f;
  f.store.put("/books/a.txt", "a book");
  TEST_ASSERT_EQUAL(401, f.call("GET", "/api/books", "", nullptr));
  TEST_ASSERT_EQUAL(401, f.call("POST", "/api/books/start?size=5", "b.txt", nullptr));
  TEST_ASSERT_EQUAL(401, f.call("POST", "/api/books/delete", "a.txt", nullptr));
  TEST_ASSERT_EQUAL(403, f.call("POST", "/api/books/start?size=5", "b.txt", kAuth, false));
  TEST_ASSERT_EQUAL(403, f.call("POST", "/api/books/delete", "a.txt", kAuth, false));
  TEST_ASSERT_EQUAL(200, f.start("b.txt", 5));
  const long long id = f.number("id");
  TEST_ASSERT_EQUAL(403, f.call("PUT", "/api/books/part?id=" + std::to_string(id) + "&at=0&crc=" + Fixture::crcOf("hello"),
                                "hello", kAuth, false));
  TEST_ASSERT_EQUAL(-1, f.store.fileSize("/books/b.txt"));
  TEST_ASSERT_TRUE(f.file("/books/a.txt") == "a book");
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_a_book_arrives_in_pieces_and_gets_its_name);
  RUN_TEST(test_a_name_with_umlauts_and_blanks_is_taken);
  RUN_TEST(test_names_that_are_paths_or_not_books_are_refused);
  RUN_TEST(test_the_space_is_checked_before_anything_is_written);
  RUN_TEST(test_sizes_out_of_range_are_refused);
  RUN_TEST(test_a_lost_answer_is_resumed_from_what_arrived);
  RUN_TEST(test_a_damaged_book_is_not_kept);
  RUN_TEST(test_a_new_upload_drops_the_unfinished_one);
  RUN_TEST(test_a_failing_card_leaves_the_books_as_they_were);
  RUN_TEST(test_a_book_is_deleted_only_in_the_books_folder);
  RUN_TEST(test_the_list_shows_only_books_sorted);
  RUN_TEST(test_a_book_with_the_longest_name_works_in_the_files_tab);
  RUN_TEST(test_a_long_folder_list_comes_in_pieces);
  RUN_TEST(test_a_file_deleted_between_two_pieces_hides_no_other);
  RUN_TEST(test_mac_leftovers_in_the_books_folder_are_seen_and_removed_but_never_books);
  RUN_TEST(test_the_last_piece_again_after_a_lost_answer_is_done);
  RUN_TEST(test_a_delete_during_an_upload_leaves_the_upload_alone);
  RUN_TEST(test_a_stale_scratch_file_counts_as_free);
  RUN_TEST(test_replacing_a_book_on_the_card_never_loses_both);
  RUN_TEST(test_a_book_the_card_would_not_let_back_is_on_the_list_again_without_a_restart);
  RUN_TEST(test_the_book_routes_need_the_password_and_the_header);
  return UNITY_END();
}
