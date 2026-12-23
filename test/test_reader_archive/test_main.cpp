// The book reader's archive code (D-83): DEFLATE (stored, fixed and dynamic codes), ZIP directories and the EPUB
// package, with what each refuses: damaged data, limits, encryption, ZIP64, copy protection.
// allow-non-english: the books under test are German.

#include <unity.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include <ZipBuilder.h>
#include <apps/reader/Epub.h>
#include <apps/reader/Flow.h>
#include <apps/reader/Inflate.h>
#include <apps/reader/Zip.h>

using namespace apps::reader;
using ziptest::StringSource;
using ziptest::ZipBuilder;

void setUp() {}
void tearDown() {}

namespace {

// From Python's zlib (raw DEFLATE): the text below at level 9, one block with dynamic codes; "Hallo \u00e4\u00f6\u00fc" at level 0.
const uint8_t kDynamic[] = {0xed, 0x8d, 0x4b, 0x0a, 0x80, 0x30, 0x0c, 0x44, 0xaf, 0x32, 0xdd, 0x17, 0x6f, 0xe1, 0xb2, 0x6b, 0xd7, 0xb5, 0x89, 0x34, 0xa0, 0x11, 0xfa, 0x41, 0xf1, 0xf4, 0x46, 0xaf, 0xa1, 0x9b, 0x61, 0x98, 0xf7, 0x60, 0x42, 0x3c, 0xd1, 0x95, 0x10, 0xf6, 0x22, 0xed, 0xf2, 0x20, 0xe1, 0xca, 0x98, 0x59, 0x88, 0xd5, 0x63, 0xdb, 0x53, 0x6e, 0xac, 0x90, 0xac, 0xa0, 0x58, 0xfa, 0x06, 0x15, 0x5b, 0xb0, 0xbe, 0x7c, 0xc0, 0xc4, 0x99, 0x3d, 0x0e, 0x4b, 0x67, 0x5d, 0x4d, 0x4c, 0x19, 0xb1, 0x2f, 0x26, 0x57, 0x8c, 0x4a, 0x8c, 0xfa, 0x30, 0x87, 0xf0, 0xdf, 0x7c, 0xfd, 0xe6, 0x06};
const uint8_t kStored[] = {0x01, 0x0c, 0x00, 0xf3, 0xff, 0x48, 0x61, 0x6c, 0x6c, 0x6f, 0x20, 0xc3, 0xa4, 0xc3, 0xb6, 0xc3, 0xbc};

std::string text() {
  std::string t;
  for (int i = 0; i < 6; ++i)
    t += "Max und Moritz, diese beiden, mochten ihn darum nicht leiden. Wehe, wehe! Wenn ich auf das Ende sehe!! ";
  return t;
}

std::string bytes(const uint8_t* data, size_t n) { return std::string(reinterpret_cast<const char*>(data), n); }

}  // namespace

// ---- DEFLATE ---------------------------------------------------------------------------------------------

void test_inflate_reads_a_stored_block() {
  std::string out;
  TEST_ASSERT_EQUAL(InflateResult::Ok, inflate(bytes(kStored, sizeof kStored), out, 100));
  TEST_ASSERT_EQUAL_STRING("Hallo \xc3\xa4\xc3\xb6\xc3\xbc", out.c_str());
}

void test_inflate_reads_dynamic_codes_with_back_references() {
  std::string out;
  TEST_ASSERT_EQUAL(InflateResult::Ok, inflate(bytes(kDynamic, sizeof kDynamic), out, 100000));
  TEST_ASSERT_EQUAL_size_t(618, out.size());
  TEST_ASSERT_TRUE(out == text());
}

void test_inflate_reads_fixed_codes() {
  const std::string data = "Fixed codes: \xc3\x9f and every byte \x01\xff.";
  std::string out;
  TEST_ASSERT_EQUAL(InflateResult::Ok, inflate(ziptest::deflateFixed(data), out, 1000));
  TEST_ASSERT_TRUE(out == data);
}

void test_inflate_refuses_a_stream_cut_short() {
  std::string out;
  for (size_t n : {size_t(0), size_t(1), sizeof kDynamic / 2, sizeof kDynamic - 1})
    TEST_ASSERT_EQUAL(InflateResult::Broken, inflate(bytes(kDynamic, n), out, 100000));
  // A stored block whose length does not match its complement.
  std::string stored = bytes(kStored, sizeof kStored);
  stored[3] ^= 0x01;
  TEST_ASSERT_EQUAL(InflateResult::Broken, inflate(stored, out, 100));
}

void test_inflate_refuses_the_reserved_block_type() {
  std::string out;
  TEST_ASSERT_EQUAL(InflateResult::Broken, inflate(std::string(1, '\x07'), out, 100));   // final, type 3
}

void test_inflate_stops_at_the_limit() {
  std::string out;
  TEST_ASSERT_EQUAL(InflateResult::TooLarge, inflate(bytes(kDynamic, sizeof kDynamic), out, 617));
  TEST_ASSERT_EQUAL(InflateResult::Ok, inflate(bytes(kDynamic, sizeof kDynamic), out, 618));
}

void test_inflate_survives_random_damage() {
  // Every single-bit flip of the dynamic block ends in one of the three results, never out of bounds (asan).
  const std::string good = bytes(kDynamic, sizeof kDynamic);
  int ok = 0;
  for (size_t bit = 0; bit < good.size() * 8; ++bit) {
    std::string bad = good;
    bad[bit / 8] ^= (char)(1 << (bit % 8));
    std::string out;
    const InflateResult r = inflate(bad, out, 2000);
    TEST_ASSERT_TRUE(out.size() <= 2000);
    ok += r == InflateResult::Ok;
  }
  TEST_ASSERT_TRUE(ok < (int)good.size() * 8);   // the damage was seen at least somewhere
}

// ---- ZIP -------------------------------------------------------------------------------------------------

void test_zip_lists_and_reads_stored_and_deflated_entries() {
  StringSource source(ZipBuilder().add("a.txt", "plain").add("dir/b.txt", text(), {true}).build("a comment"));
  Zip zip;
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.open(source));
  TEST_ASSERT_EQUAL_size_t(2, zip.entries().size());
  const Zip::Entry* a = zip.find("a.txt");
  const Zip::Entry* b = zip.find("dir/b.txt");
  TEST_ASSERT_NOT_NULL(a);
  TEST_ASSERT_NOT_NULL(b);
  TEST_ASSERT_NULL(zip.find("b.txt"));
  std::string out;
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.read(*a, out, 100));
  TEST_ASSERT_EQUAL_STRING("plain", out.c_str());
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.read(*b, out, 100000));
  TEST_ASSERT_TRUE(out == text());
}

void test_zip_refuses_what_is_not_one() {
  Zip zip;
  StringSource notZip("This is a text file, long enough to have no end record of a ZIP directory in it.");
  TEST_ASSERT_EQUAL(Zip::Error::NotZip, zip.open(notZip));
  StringSource empty("");
  TEST_ASSERT_EQUAL(Zip::Error::NotZip, zip.open(empty));
  StringSource unreadable(ZipBuilder().add("a", "b").build(), true);
  TEST_ASSERT_EQUAL(Zip::Error::Unreadable, zip.open(unreadable));
  // The directory points past the end of the file.
  std::string cut = ZipBuilder().add("a", "b").build();
  cut[cut.size() - 6] = (char)0x7F;
  StringSource broken(cut);
  TEST_ASSERT_EQUAL(Zip::Error::NotZip, zip.open(broken));
}

// An archive opened again, and not one: nothing of the one before is found in it.
void test_zip_opened_again_keeps_nothing_of_the_last() {
  StringSource good(ZipBuilder().add("mimetype", "application/epub+zip").add("a.txt", "A").build());
  StringSource bad("kein ZIP");
  Zip zip;
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.open(good));
  TEST_ASSERT_NOT_NULL(zip.find("a.txt"));
  TEST_ASSERT_TRUE(zip.open(bad) != Zip::Error::None);
  TEST_ASSERT_NULL(zip.find("a.txt"));
  TEST_ASSERT_NULL(zip.find("mimetype"));
}

void test_zip_refuses_zip64_encryption_and_other_methods() {
  Zip zip;
  StringSource zip64(ZipBuilder().add("a", "b").build("", true));
  TEST_ASSERT_EQUAL(Zip::Error::Unsupported, zip.open(zip64));

  ZipBuilder::Options encrypted;
  encrypted.encrypted = true;
  ZipBuilder::Options bzip2;
  bzip2.method = 12;
  StringSource other(ZipBuilder().add("e", "secret", encrypted).add("z", "zzz", bzip2).add("ok", "fine").build());
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.open(other));
  std::string out;
  TEST_ASSERT_EQUAL(Zip::Error::Unsupported, zip.read(*zip.find("e"), out, 100));
  TEST_ASSERT_EQUAL(Zip::Error::Unsupported, zip.read(*zip.find("z"), out, 100));
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.read(*zip.find("ok"), out, 100));
}

void test_zip_keeps_to_the_limit() {
  StringSource source(ZipBuilder().add("s", text()).add("d", text(), {true}).build());
  Zip zip;
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.open(source));
  std::string out;
  TEST_ASSERT_EQUAL(Zip::Error::TooLarge, zip.read(*zip.find("s"), out, 100));
  TEST_ASSERT_EQUAL(Zip::Error::TooLarge, zip.read(*zip.find("d"), out, 100));
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.read(*zip.find("d"), out, 618));
}

// A directory that gives sizes the file cannot have is refused before anything is read or unpacked: one damaged
// book must not take all the memory just by being looked at for its title. The counter-checks: the same entries
// with the true sizes read.
void test_zip_bounds_what_it_reads_by_the_file_and_the_sizes() {
  const std::string big(64 * 1024, 'x');
  ZipBuilder::Options hugePacked;
  hugePacked.directoryPacked = 0x7FFFFFF0;
  ZipBuilder::Options storedLonger;
  storedLonger.directoryPacked = 60000;   // a stored entry of 100 bytes that claims 60000, within the file
  ZipBuilder::Options deflatedHuge;
  deflatedHuge.deflate = true;
  deflatedHuge.directoryPacked = 50000;   // within the file, but far more than 100 bytes deflate to
  ZipBuilder::Options beyond;
  beyond.deflate = true;
  beyond.directorySize = 1 << 20;
  beyond.directoryPacked = 900000;   // a fair size for a megabyte, but past the end of this file
  ZipBuilder::Options shortClaim;
  shortClaim.deflate = true;
  shortClaim.directorySize = 1000;   // unpacks to 64 KB
  StringSource source(ZipBuilder()
                          .add("picture", big)
                          .add("huge", std::string(100, 'a'), hugePacked)
                          .add("stored", std::string(100, 'b'), storedLonger)
                          .add("deflated", std::string(100, 'c'), deflatedHuge)
                          .add("beyond", std::string(100, 'd'), beyond)
                          .add("short", big, shortClaim)
                          .add("good", text(), {true})
                          .build());
  Zip zip;
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.open(source));
  std::string out;
  source.largestRead = 0;
  for (const char* name : {"huge", "stored", "deflated", "beyond"}) {
    TEST_ASSERT_EQUAL_MESSAGE(Zip::Error::Broken, zip.read(*zip.find(name), out, 1 << 20), name);
    TEST_ASSERT_TRUE(out.empty());
  }
  TEST_ASSERT_TRUE(source.largestRead <= 30);   // at most a local header was read
  TEST_ASSERT_EQUAL(Zip::Error::Broken, zip.read(*zip.find("short"), out, 1 << 20));
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.read(*zip.find("good"), out, 1 << 20));
  TEST_ASSERT_EQUAL_STRING(text().c_str(), out.c_str());
  TEST_ASSERT_EQUAL(Zip::Error::None, zip.read(*zip.find("picture"), out, 1 << 20));
}

namespace {

// About `bytes` of XHTML: a block of `block` bytes of paragraphs of words from a simple generator, repeated, so
// that a DEFLATE stream with back references `block` bytes back (ZipEntryOptions::repeatDistance) packs it.
std::string novel(size_t bytes, size_t block) {
  static const char* words[] = {"Holzhacker", "Walde", "Frau", "Kinder", "Brot", "Teuerung", "Gedanken", "Sorgen",
                                "und", "der", "die", "das", "einmal", "abends", "Bette", "seufzte", "sprach"};
  std::string one;
  uint32_t seed = 12345;
  while (one.size() < block) {
    one += "<p>";
    for (int w = 0; w < 25; ++w) {
      seed = seed * 1103515245u + 12345u;
      one += words[(seed >> 16) % 17];
      one += w == 24 ? "." : " ";
    }
    one += "</p>";
  }
  one.resize(block);   // a block may end inside a tag: the next one goes on from there
  std::string out;
  while (out.size() < bytes) out += one;
  return out + "<p>Ende.</p>";
}

std::string page(const std::string& body) {
  return "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body>" + body + "</body></html>";
}

}  // namespace

// A chapter of 600 KB (a novel in one XHTML file, as some converters write it) is read in parts of about
// Epub::kPart: they join to exactly the flow of the whole, in order or not, stored or packed with back references
// far back, and the card is read in small pieces only.
void test_epub_reads_a_long_chapter_in_parts_that_join_to_the_whole() {
  const std::string body = novel(600 * 1024, 31000);
  const std::string whole = flow::fromXhtml(page(body));
  for (bool deflate : {true, false}) {
    ZipBuilder::Options o;
    o.deflate = deflate;
    o.repeatDistance = 31000;
    StringSource source(ziptest::epubWithChapters({"<p>Titelbild</p>", body, "<p>Ende.</p>"}, {{}, o, {}}));
    Epub epub;
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
    source.largestRead = 0;   // the directory is read whole; the chapter in pieces
    TEST_ASSERT_EQUAL_size_t(1, epub.parts(0));
    const size_t n = epub.parts(1);
    TEST_ASSERT_EQUAL_size_t(epub.chapters()[1].size / Epub::kPart, n);
    TEST_ASSERT_TRUE(n >= 4);
    std::vector<std::string> parts(n);
    std::string joined;
    for (size_t p = 0; p < n; ++p) {
      TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(1, p, parts[p]));
      TEST_ASSERT_TRUE(parts[p].size() > Epub::kPart / 2);
      TEST_ASSERT_TRUE(parts[p].size() < 2 * Epub::kPart);   // a part's text, never the chapter's
      if (p > 0) TEST_ASSERT_EQUAL_CHAR('\n', joined.back());   // a part ends with its paragraph
      joined += parts[p];
    }
    TEST_ASSERT_TRUE(joined == whole);
    TEST_ASSERT_TRUE(source.largestRead <= InflateStream::kInputBlock);
    // Out of order: the same parts.
    std::string again;
    for (size_t p : {n - 1, (size_t)1, (size_t)0, n - 2, (size_t)2}) {
      TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(1, p, again));
      TEST_ASSERT_TRUE(again == parts[p]);
    }
    std::string all;
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.chapter(1, all));
    TEST_ASSERT_TRUE(all == whole);
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.chapter(2, all));
    TEST_ASSERT_EQUAL_STRING("Ende.\n", all.c_str());
  }
  // A file that ends in the middle of its text (no closing tags): the last part has that text too.
  const std::string cut = page(body) + "<p>Letzte Worte ohne Ende";
  ZipBuilder::Options o;
  o.deflate = true;
  StringSource source(ziptest::epubWithChapters({cut}, {o}, false));
  Epub epub;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
  std::string all;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.chapter(0, all));
  TEST_ASSERT_TRUE(all == flow::fromXhtml(cut));
  TEST_ASSERT_TRUE(all.size() > 22 && all.compare(all.size() - 23, 23, "Letzte Worte ohne Ende\n") == 0);
}

// A part far into a long chapter is reached a step at a time (prepare() within a budget), after which reading it
// costs about the part alone; going back costs no more than the way from the nearest copy kept on the way.
void test_epub_reaches_a_far_part_step_by_step_and_goes_back_cheaply() {
  ZipBuilder::Options stored;
  const std::string body = novel(2 * 1024 * 1024, 31000);
  StringSource source(ziptest::epubWithChapters({body}, {stored}));
  Epub epub;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
  const size_t n = epub.parts(0);
  TEST_ASSERT_EQUAL_size_t(16, n);
  int passes = 0;
  while (!epub.prepare(0, n - 1, 256 * 1024)) ++passes;
  TEST_ASSERT_TRUE(passes >= 6 && passes <= 8);   // 2 MB in steps of 256 KB
  const int blocksOfAPart = (int)(Epub::kPart / InflateStream::kInputBlock) + 2;
  int before = source.reads;
  std::string out;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(0, n - 1, out));
  TEST_ASSERT_TRUE(source.reads - before <= blocksOfAPart);
  TEST_ASSERT_TRUE(out.find("Ende.") != std::string::npos);
  // Back to part n - 3: from the copy kept at part n - 4 (one every n / kMarks parts), not from the start.
  before = source.reads;
  TEST_ASSERT_TRUE(epub.prepare(0, n - 3, 1));
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(0, n - 3, out));
  TEST_ASSERT_TRUE(source.reads - before <= 2 * blocksOfAPart);
  const std::string partBack = out;
  // Back before every copy (from the start again), then forward: the copies further on still hold.
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(0, 1, out));
  before = source.reads;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(0, n - 3, out));
  TEST_ASSERT_TRUE(source.reads - before <= 2 * blocksOfAPart);
  TEST_ASSERT_TRUE(out == partBack);
  // The same text as on the way through.
  Epub fresh;
  StringSource second(ziptest::epubWithChapters({body}, {stored}));
  TEST_ASSERT_EQUAL(Epub::Error::None, fresh.open(second));
  std::string expected;
  for (size_t p = 0; p <= n - 3; ++p) TEST_ASSERT_EQUAL(Epub::Error::None, fresh.part(0, p, expected));
  TEST_ASSERT_TRUE(out == expected);
}

// A stream holds no more than its window and a block of input, however long it is, and gives the same bytes in
// pieces of any size as in one.
void test_inflate_stream_holds_a_bounded_amount() {
  std::string data;
  for (int i = 0; data.size() < 700 * 1024; ++i) data += "Absatz " + std::to_string(i) + ": " + text();
  for (size_t distance : {(size_t)0, (size_t)31000}) {
    const std::string packed = ziptest::deflateFixed(data, distance);
    StringSource source(packed);
    InflateStream stream;
    stream.begin(source, 0, packed.size(), data.size(), false);
    std::string out;
    size_t most = 0;
    for (size_t want = 1; !stream.finished(); want = want * 3 % 70001 + 1) {
      TEST_ASSERT_EQUAL(InflateResult::Ok, stream.more(out, want));
      most = std::max(most, stream.held());
    }
    TEST_ASSERT_TRUE(out == data);
    TEST_ASSERT_TRUE(most <= 2 * InflateStream::kWindow + InflateStream::kInputBlock);
    TEST_ASSERT_TRUE(most >= InflateStream::kWindow);
  }
}

// A copy taken in the middle of a block holds the block's codes (kept on the heap, not on the stack): put into
// another stream, a fresh one or one that read elsewhere, it goes on where the copy was taken.
void test_inflate_a_copy_put_into_another_stream_goes_on_from_its_place() {
  std::string data;
  for (int i = 0; data.size() < 200 * 1024; ++i) data += "Absatz " + std::to_string(i) + ": " + text();
  const std::string packed = ziptest::deflateFixed(data);
  StringSource source(packed);
  InflateStream stream;
  stream.begin(source, 0, packed.size(), data.size(), false);
  std::string head;
  TEST_ASSERT_EQUAL(InflateResult::Ok, stream.more(head, 70000));
  const InflateStream copy = stream.mark();
  std::string rest = head;
  InflateStream fresh;
  fresh = copy;
  while (!fresh.finished()) TEST_ASSERT_EQUAL(InflateResult::Ok, fresh.more(rest, 50000));
  TEST_ASSERT_TRUE(rest == data);
  StringSource stored(data);
  InflateStream other;
  other.begin(stored, 0, data.size(), data.size(), true);
  std::string elsewhere;
  TEST_ASSERT_EQUAL(InflateResult::Ok, other.more(elsewhere, 1000));
  other = copy;
  rest = head;
  while (!other.finished()) TEST_ASSERT_EQUAL(InflateResult::Ok, other.more(rest, 50000));
  TEST_ASSERT_TRUE(rest == data);
}

// A chapter larger than Epub::kMaxChapter is refused with its own error. A chapter of 100 KB markup with one line
// of text keeps room for that line, not for its markup.
// A chapter whose data ends before the size its directory gives (about 1 MB of 2 MB): the way to a part behind
// the end is read with a budget, a step at a time, and the part then says why at once, without reading the way
// again in one call. The next try reads again.
void test_epub_a_part_that_cannot_be_reached_is_said_without_reading_again() {
  ZipBuilder::Options shortened;
  shortened.deflate = true;
  shortened.directorySize = 2 * 1024 * 1024;
  StringSource source(ziptest::epubWithChapters({novel(1024 * 1024, 2000)}, {shortened}));
  Epub epub;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
  const size_t last = epub.parts(0) - 1;
  TEST_ASSERT_TRUE(last >= 12);
  int calls = 0;
  while (!epub.prepare(0, last, 512 * 1024) && calls < 100) ++calls;
  TEST_ASSERT_TRUE(calls >= 1);   // the way to the end of the data took more than one call
  const int reads = source.reads;
  std::string flow;
  TEST_ASSERT_EQUAL(Epub::Error::Broken, epub.part(0, last, flow));
  TEST_ASSERT_EQUAL(reads, source.reads);
  TEST_ASSERT_TRUE(flow.empty());
  TEST_ASSERT_EQUAL(Epub::Error::Broken, epub.part(0, last, flow));   // asked again without getting ready: read
  TEST_ASSERT_TRUE(source.reads > reads);
}

void test_epub_refuses_a_chapter_beyond_its_limit() {
  std::string pictures;
  while (pictures.size() < 100000) pictures += "<div class=\"figure\"><img src=\"bild.png\" alt=\"\"/></div>";
  pictures += "<p>Ein Bild.</p>";
  ZipBuilder::Options deflate;
  deflate.deflate = true;
  ZipBuilder::Options huge = deflate;
  huge.directorySize = (int64_t)Epub::kMaxChapter + 1;
  StringSource source(ziptest::epubWithChapters({"<p>Kurz.</p>", pictures}, {huge, deflate}));
  Epub epub;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
  std::string flow;
  TEST_ASSERT_EQUAL(Epub::Error::TooLarge, epub.part(0, 0, flow));
  TEST_ASSERT_TRUE(flow.empty());
  TEST_ASSERT_EQUAL_size_t(1, epub.parts(0));   // refused whole: not 64 parts that each say so
  // A directory that claims nearly 4 GB: one part too, not 32767 of them.
  ZipBuilder::Options claims = deflate;
  claims.directorySize = 0xFFFFFFFEll;
  StringSource crafted(ziptest::epubWithChapters({"<p>Kurz.</p>"}, {claims}));
  Epub big;
  TEST_ASSERT_EQUAL(Epub::Error::None, big.open(crafted));
  TEST_ASSERT_EQUAL_size_t(1, big.parts(0));
  TEST_ASSERT_EQUAL(Epub::Error::TooLarge, big.part(0, 0, flow));
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(1, 0, flow));
  TEST_ASSERT_TRUE(flow.size() < 100);
  TEST_ASSERT_TRUE(flow.capacity() < 8192);
  // A whole Bible in one file is readable.
  TEST_ASSERT_TRUE(Epub::kMaxChapter >= 8u * 1024u * 1024u);
}

// A book with the given manifest and spine (the inside of each), its files, and a nav document.
std::string packaged(const std::string& manifest, const std::string& spine,
                     const std::vector<std::pair<std::string, std::string>>& files, const std::string& nav = "",
                     ZipBuilder::Options options = {}) {
  ZipBuilder zip;
  zip.add("mimetype", "application/epub+zip");
  zip.add("META-INF/container.xml", "<container><rootfiles><rootfile full-path=\"content.opf\"/></rootfiles></container>");
  for (const auto& f : files) zip.add(f.first, f.second, options);
  std::string items = manifest;
  if (!nav.empty()) items += "<item id=\"nav\" href=\"nav.xhtml\" properties=\"nav\"/>";
  zip.add("content.opf", "<package><metadata/><manifest>" + items + "</manifest><spine>" + spine + "</spine></package>");
  if (!nav.empty()) zip.add("nav.xhtml", "<html><body><nav epub:type=\"toc\"><ol>" + nav + "</ol></nav></body></html>");
  return zip.build();
}

// A package that names one large file many times would make thousands of parts: over kMaxSections parts in all,
// or more spine entries than that, the book is refused before they are kept.
void test_epub_refuses_a_book_of_too_many_parts() {
  std::string text;
  while (text.size() < 10000) text += "<p>Ein Absatz.</p>";
  ZipBuilder::Options claims;
  claims.deflate = true;
  claims.directorySize = (int64_t)Epub::kMaxChapter;   // 64 parts, from 10 KB on the card
  auto spineOf = [](size_t n) {
    std::string spine;
    for (size_t i = 0; i < n; ++i) spine += "<itemref idref=\"a\"/>";
    return spine;
  };
  const std::string manifest = "<item id=\"a\" href=\"a.xhtml\"/>";
  const size_t fits = Epub::kMaxSections / 64;
  StringSource most(packaged(manifest, spineOf(fits), {{"a.xhtml", text}}, "", claims));
  Epub epub;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(most));
  TEST_ASSERT_EQUAL_size_t(fits, epub.chapters().size());
  TEST_ASSERT_EQUAL_size_t(64, epub.parts(0));
  StringSource over(packaged(manifest, spineOf(fits + 1), {{"a.xhtml", text}}, "", claims));
  Epub refused;
  TEST_ASSERT_EQUAL(Epub::Error::NotEpub, refused.open(over));
  TEST_ASSERT_TRUE(refused.chapters().size() <= fits + 1);
  // Spine entries, of small files or none: kMaxSections of them, and one more.
  const std::string small = "<item id=\"b\" href=\"b.xhtml\"/>";
  std::string spine;
  for (size_t i = 0; i < Epub::kMaxSections; ++i) spine += "<itemref idref=\"b\"/>";
  StringSource full(packaged(small, spine, {{"b.xhtml", "<p>x</p>"}}));
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(full));
  TEST_ASSERT_EQUAL_size_t(Epub::kMaxSections, epub.chapters().size());
  StringSource longer(packaged(small, spine + "<itemref idref=\"zz\"/>", {{"b.xhtml", "<p>x</p>"}}));
  TEST_ASSERT_EQUAL(Epub::Error::NotEpub, epub.open(longer));
}

// Paths cost bytes, not entries: one longer than kMaxPath, or more than kMaxPaths of them in the manifest, and the
// book is refused; so is a manifest of more than kMaxSections items. A chapter's path is its archive entry's name,
// not a copy, however often the spine names it.
void test_epub_bounds_the_bytes_of_its_paths() {
  auto withPaths = [](const std::string& folder, size_t items, size_t hrefLength) {
    ZipBuilder zip;
    zip.add("mimetype", "application/epub+zip");
    const std::string opf = folder + "content.opf";
    zip.add("META-INF/container.xml", "<container><rootfiles><rootfile full-path=\"" + opf + "\"/></rootfiles></container>");
    const std::string first = std::string(hrefLength - 6, 'c') + ".xhtml";   // hrefLength bytes
    zip.add(folder + first, "<p>Text.</p>");
    std::string manifest = "<item id=\"c\" href=\"" + first + "\"/>";
    for (size_t i = 1; i < items; ++i) manifest += "<item id=\"u" + std::to_string(i) + "\" href=\"u.xhtml\"/>";
    zip.add(opf, "<package><metadata/><manifest>" + manifest + "</manifest><spine><itemref idref=\"c\"/></spine></package>");
    return zip.build();
  };
  Epub epub;
  // A path of exactly kMaxPath bytes (the folder and the name), and one byte more.
  const std::string folder = "OEBPS/";
  StringSource fits(withPaths(folder, 1, Epub::kMaxPath - folder.size()));
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(fits));
  TEST_ASSERT_EQUAL_size_t(Epub::kMaxPath, epub.chapters()[0].path.size());
  StringSource longer(withPaths(folder, 1, Epub::kMaxPath - folder.size() + 1));
  TEST_ASSERT_EQUAL(Epub::Error::NotEpub, epub.open(longer));
  // A package in a long folder: each item's path has the folder. Over kMaxPaths in all, refused.
  const std::string deep = std::string(1000, 'd') + "/";
  const size_t each = deep.size() + std::string("u.xhtml").size();
  const size_t most = Epub::kMaxPaths / each;
  StringSource under(withPaths(deep, most - 1, 16));
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(under));
  StringSource over(withPaths(deep, most + 2, 16));
  TEST_ASSERT_EQUAL(Epub::Error::NotEpub, epub.open(over));
  // The package's own path is no longer than kMaxPath either.
  StringSource hidden(withPaths(std::string(Epub::kMaxPath, 'p') + "/", 1, 16));
  TEST_ASSERT_EQUAL(Epub::Error::NotEpub, epub.open(hidden));
  // Manifest items: kMaxSections of them, and one more.
  StringSource full(withPaths("", Epub::kMaxSections, 16));
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(full));
  StringSource more(withPaths("", Epub::kMaxSections + 1, 16));
  TEST_ASSERT_EQUAL(Epub::Error::NotEpub, epub.open(more));
  // One file named by the whole spine: one path in memory.
  std::string spine;
  for (int i = 0; i < 100; ++i) spine += "<itemref idref=\"a\"/>";
  StringSource repeated(packaged("<item id=\"a\" href=\"a.xhtml\"/>", spine, {{"a.xhtml", "<p>x</p>"}}));
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(repeated));
  TEST_ASSERT_EQUAL_size_t(100, epub.chapters().size());
  TEST_ASSERT_TRUE(epub.chapters()[0].path.data() == epub.chapters()[99].path.data());
}

// A size in the directory that the packed data cannot unpack to (deflate packs at most 1032 to 1; stored data is
// its own size) is not trusted for the parts: the chapter is one part, refused when read.
void test_epub_does_not_trust_a_size_the_data_cannot_have() {
  std::string flow;
  ZipBuilder::Options deflate;
  deflate.deflate = true;
  std::string body;
  while (body.size() < 400) body += "<p>Kurz.</p>";   // over 128 KB at 1032 to 1
  ZipBuilder::Options most = deflate, over = deflate, stored;
  const uint64_t packed = ziptest::deflateFixed("<html xmlns=\"http://www.w3.org/1999/xhtml\"><body>" + body + "</body></html>").size();
  most.directorySize = (int64_t)std::min<uint64_t>(packed * 1032, Epub::kMaxChapter);
  over.directorySize = (int64_t)(packed * 1032 + 1);
  stored.directorySize = 4 * 1024 * 1024;   // stored, 50 bytes on the card
  StringSource a(ziptest::epubWithChapters({body, body, body}, {most, over, stored}));
  Epub epub;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(a));
  TEST_ASSERT_TRUE(epub.parts(0) > 1);
  TEST_ASSERT_EQUAL_size_t(1, epub.parts(1));
  TEST_ASSERT_EQUAL_size_t(1, epub.parts(2));
  TEST_ASSERT_TRUE(epub.part(1, 0, flow) != Epub::Error::None);
  TEST_ASSERT_TRUE(epub.part(2, 0, flow) != Epub::Error::None);
  TEST_ASSERT_TRUE(Zip::plausible({"x", 8, false, 1000, 1032000, 0}));
  TEST_ASSERT_FALSE(Zip::plausible({"x", 8, false, 1000, 1032001, 0}));
  TEST_ASSERT_FALSE(Zip::plausible({"x", 0, false, 1000, 1001, 0}));
}

namespace {

// The best of three times to open a package of `chapters` chapters, in seconds; the one at `titled` is the first of
// z.xhtml, which the contents name last.
double openSeconds(const std::string& package, size_t chapters, size_t titled) {
  StringSource source(package);
  double best = 1e9;
  for (int i = 0; i < 3; ++i) {
    Epub epub;
    const auto start = std::chrono::steady_clock::now();
    const Epub::Error error = epub.open(source);
    best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    TEST_ASSERT_EQUAL(Epub::Error::None, error);
    TEST_ASSERT_EQUAL_size_t(chapters, epub.chapters().size());
    TEST_ASSERT_EQUAL_STRING("Ende", epub.chapters()[titled].title.c_str());
  }
  return best;
}

std::string times(size_t n, const std::string& text) {
  std::string out;
  for (size_t i = 0; i < n; ++i) out += text;
  return out;
}

const char* const kLastItem = "<item id=\"z\" href=\"z.xhtml\"/>";
const char* const kLastTitle = "<li><a href=\"z.xhtml\">Ende</a></li>";

// The three lookups of opening a book, each made as often as the limits allow and each over a long list in which
// what is looked for is the last or not there at all. `n` is up to 16000.

// The spine's names in a long manifest.
std::string manyManifestEntries(size_t n) {
  std::string manifest;
  for (size_t i = 0; i < n; ++i) manifest += "<item id=\"u" + std::to_string(i) + "\" href=\"u.xhtml\"/>";
  return packaged(manifest + kLastItem, times(n, "<itemref idref=\"z\"/>"), {{"z.xhtml", "<p>z</p>"}}, kLastTitle);
}

// The chapters' files in a long directory of the archive.
std::string manyFiles(size_t n) {
  std::vector<std::pair<std::string, std::string>> files;
  for (size_t i = 0; i < n / 4; ++i) files.push_back({"c" + std::to_string(i) + ".xhtml", ""});
  files.push_back({"z.xhtml", "<p>z</p>"});
  return packaged(kLastItem, times(n, "<itemref idref=\"z\"/>"), files, kLastTitle);
}

// The names of the contents among many chapters.
std::string manyNamesInTheContents(size_t n) {
  std::string manifest, spine, nav;
  std::vector<std::pair<std::string, std::string>> files;
  for (size_t i = 0; i < n / 4; ++i) {
    const std::string c = "c" + std::to_string(i);
    manifest += "<item id=\"" + c + "\" href=\"" + c + ".xhtml\"/>";
    spine += "<itemref idref=\"" + c + "\"/>";
    files.push_back({c + ".xhtml", ""});
  }
  files.push_back({"z.xhtml", "<p>z</p>"});
  for (size_t i = 0; i < n; ++i) nav += "<li><a href=\"x" + std::to_string(i) + ".xhtml\">N</a></li>";
  return packaged(manifest + kLastItem, spine + "<itemref idref=\"z\"/>", files, nav + kLastTitle);
}

}  // namespace

// Crafted packages near the limits of a book are opened in about the time of reading them: each lookup is a search
// in a sorted index, not a walk through all. Four times the entries must take less than seven times as long (a walk
// for each would be up to sixteen). The two times are compared with each other and not with a clock: a limit in
// milliseconds failed on GitHub's slower machines under the sanitizers, 1.9 s against 1.5 s, with nothing wrong in
// the code. One package for all three lookups would not do: reading it hides the time of a walk.
void test_epub_the_time_to_open_grows_with_the_entries_and_not_their_square() {
  struct Case { const char* name; std::string (*package)(size_t); size_t smallChapters, largeChapters; bool repeated; };
  const Case cases[] = {
      {"manifest", manyManifestEntries, 4000, 16000, true},
      {"files", manyFiles, 4000, 16000, true},
      {"contents", manyNamesInTheContents, 1001, 4001, false},
  };
  for (const Case& c : cases) {
    const double small = openSeconds(c.package(4000), c.smallChapters, c.repeated ? 0 : c.smallChapters - 1);
    const double large = openSeconds(c.package(16000), c.largeChapters, c.repeated ? 0 : c.largeChapters - 1);
    char text[128];
    snprintf(text, sizeof text, "%s: %.1f ms, four times the entries %.1f ms (%.1f times)", c.name, small * 1e3,
             large * 1e3, large / small);
    printf("open %s\n", text);
    TEST_ASSERT_TRUE_MESSAGE(large < 7 * small, text);
  }
}

// A name twice (in the directory, the manifest, or the spine): the first is the one, as a reader in order finds it.
void test_epub_a_name_given_twice_is_the_first() {
  // Many times, among names that sort before and after it, so that a sort that does not keep the order of equal
  // names would mix them up.
  ZipBuilder zip;
  zip.add("mimetype", "application/epub+zip");
  zip.add("META-INF/container.xml", "<container><rootfiles><rootfile full-path=\"content.opf\"/></rootfiles></container>");
  std::string manifest = "<item id=\"nav\" href=\"nav.xhtml\" properties=\"nav\"/>";
  std::string spine;
  for (int i = 0; i < 300; ++i) {
    const std::string n = std::to_string(299 - i);
    zip.add("b" + n + ".xhtml", "<p>b</p>");
    zip.add("a.xhtml", i == 0 ? "<p>Erstes.</p>" : "<p>Weiteres.</p>");
    manifest += "<item id=\"b" + n + "\" href=\"b" + n + ".xhtml\"/>";
    manifest += "<item id=\"x\" href=\"" + std::string(i == 0 ? "a.xhtml" : "b" + n + ".xhtml") + "\"/>";
    spine += "<itemref idref=\"x\"/>";
  }
  zip.add("content.opf", "<package><metadata/><manifest>" + manifest + "</manifest><spine>" + spine + "</spine></package>");
  zip.add("nav.xhtml", "<html><body><nav epub:type=\"toc\"><ol><li><a href=\"a.xhtml\">Titel</a></li></ol></nav></body></html>");
  StringSource source(zip.build());
  Epub epub;
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
  TEST_ASSERT_EQUAL_size_t(300, epub.chapters().size());
  std::string flow;
  for (size_t c = 0; c < 300; c += 37) {
    TEST_ASSERT_EQUAL_STRING("a.xhtml", std::string(epub.chapters()[c].path).c_str());
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(c, 0, flow));
    TEST_ASSERT_TRUE(flow.find("Erstes.") != std::string::npos);
  }
  TEST_ASSERT_EQUAL_STRING("Titel", epub.chapters()[0].title.c_str());
  for (size_t c = 1; c < 300; ++c) TEST_ASSERT_EQUAL_STRING("", epub.chapters()[c].title.c_str());
}

// Deflate data as stored blocks: before each piece of `pieces`, `empty[i]` bytes of empty stored blocks (five bytes
// each, nothing unpacked), then the piece in blocks of up to 65535 bytes; the last block is final (an empty last
// piece: empty blocks after the data).
std::string storedBlocks(const std::vector<std::string>& pieces, const std::vector<size_t>& empty) {
  std::string out;
  auto block = [&](bool last, std::string_view data) {
    out += (char)(last ? 1 : 0);
    const uint16_t n = (uint16_t)data.size();
    out += (char)(n & 0xFF);
    out += (char)(n >> 8);
    out += (char)(~n & 0xFF);
    out += (char)((uint16_t)~n >> 8);
    out += data;
  };
  for (size_t i = 0; i < pieces.size(); ++i) {
    for (size_t k = 0; i < empty.size() && k + 5 <= empty[i]; k += 5) block(false, "");
    if (pieces[i].empty() && i + 1 == pieces.size()) block(true, "");
    for (size_t at = 0; at < pieces[i].size(); at += 65535) {
      const std::string_view part = std::string_view(pieces[i]).substr(at, 65535);
      block(i + 1 == pieces.size() && at + part.size() >= pieces[i].size(), part);
    }
  }
  return out;
}

// A chapter whose packed data unpacks to nothing for long stretches (empty stored blocks) is damaged: a part that
// would take more packed bytes than its size, an eighth and kPackedSlack is refused before they are all read, and
// the way to a far part counts the packed bytes it reads.
void test_epub_packed_data_that_unpacks_to_nothing_is_bounded() {
  const std::string xhtml = "<html><body>" + novel(2 * 1024 * 1024 - 40, 2000) + "</body></html>";
  size_t parts = 1;   // the empty blocks go where each part's XHTML starts
  auto book = [&](const std::vector<size_t>& empty, size_t after = 0) {
    std::vector<std::string> pieces;
    for (size_t p = 0; p < parts; ++p) pieces.push_back(xhtml.substr(p * xhtml.size() / parts, (p + 1) * xhtml.size() / parts - p * xhtml.size() / parts));
    std::vector<size_t> empties = empty;
    if (after) {
      empties.resize(parts + 1);
      empties[parts] = after;
      pieces.push_back("");
    }
    ZipBuilder::Options raw;
    raw.method = 8;
    raw.directorySize = (int64_t)xhtml.size();
    return ziptest::epubWithChapters({storedBlocks(pieces, empties)}, {raw}, false);
  };
  std::string flow;
  {
    StringSource plain(book({}));
    Epub probe;
    TEST_ASSERT_EQUAL(Epub::Error::None, probe.open(plain));
    parts = probe.parts(0);
    TEST_ASSERT_EQUAL(Epub::Error::None, probe.part(0, parts - 1, flow));
  }
  {
    // 240 KB of empty blocks before the first part: past its bound (about 176 KB), refused.
    StringSource source(book({240 * 1024}));
    Epub epub;
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
    TEST_ASSERT_EQUAL_size_t(parts, epub.parts(0));
    const uint64_t before = source.bytes;
    TEST_ASSERT_EQUAL(Epub::Error::Broken, epub.part(0, 0, flow));
    TEST_ASSERT_TRUE_MESSAGE(source.bytes - before <= 200 * 1024, std::to_string(source.bytes - before).c_str());
  }
  {
    // 44 KB before each of the first five parts: within each part's bound, and read. The way to the last part
    // counts them: a pass of 512 KB takes three such parts (172 KB each), not four.
    StringSource source(book({44 * 1024, 44 * 1024, 44 * 1024, 44 * 1024, 44 * 1024}));
    Epub epub;
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
    const uint64_t before = source.bytes;
    TEST_ASSERT_FALSE(epub.prepare(0, parts - 1, 512 * 1024));
    TEST_ASSERT_TRUE_MESSAGE(source.bytes - before < 600 * 1024, std::to_string(source.bytes - before).c_str());
    while (!epub.prepare(0, parts - 1, 512 * 1024)) {
    }
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(0, parts - 1, flow));
    TEST_ASSERT_TRUE(flow.size() > 1000);
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.part(0, 0, flow));
  }
  {
    // 240 KB of empty blocks after the last byte: the check that the stream ends there is bounded too.
    StringSource source(book({}, 240 * 1024));
    Epub epub;
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
    while (!epub.prepare(0, parts - 1, 512 * 1024)) {
    }
    const uint64_t before = source.bytes;
    TEST_ASSERT_EQUAL(Epub::Error::Broken, epub.part(0, parts - 1, flow));
    TEST_ASSERT_TRUE_MESSAGE(source.bytes - before <= 200 * 1024, std::to_string(source.bytes - before).c_str());
  }
}

// ---- EPUB ------------------------------------------------------------------------------------------------

void test_epub_reads_title_language_chapters_and_their_titles() {
  for (bool deflate : {false, true}) {
    StringSource source(ziptest::smallEpub(3, deflate));
    Epub epub;
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
    TEST_ASSERT_EQUAL_STRING("Ein kleines Buch", epub.title().c_str());
    TEST_ASSERT_EQUAL_STRING("de-DE", epub.language().c_str());
    TEST_ASSERT_EQUAL_size_t(3, epub.chapters().size());
    TEST_ASSERT_EQUAL_STRING("OEBPS/text/c2.xhtml", std::string(epub.chapters()[1].path).c_str());
    TEST_ASSERT_EQUAL_STRING("Kapitel 3", epub.chapters()[2].title.c_str());
    std::string flow;
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.chapter(1, flow));
    // A heading, then the paragraph, entities resolved; the head's title and style are not text.
    TEST_ASSERT_TRUE(flow.find(std::string(1, flow::kHeading) + "Kapitel 2\n") != std::string::npos);
    TEST_ASSERT_TRUE(flow.find("Text des Kapitels 2 mit \xc3\xa4 und \xe2\x80\x9eZitat\xe2\x80\x9c.") != std::string::npos);
    TEST_ASSERT_TRUE(flow.find("p{}") == std::string::npos);
    TEST_ASSERT_EQUAL(Epub::Error::NoChapters, epub.chapter(3, flow));   // past the last
  }
}

void test_epub_titles_from_an_ncx_and_a_spine_that_skips_extras() {
  // With the spine's toc attribute, and without it: then the NCX is found by its media type.
  for (const char* spineTag : {"<spine toc=\"ncx\">", "<spine>"}) {
    ZipBuilder zip;
    zip.add("META-INF/container.xml", "<container><rootfiles><rootfile full-path=\"book.opf\"/></rootfiles></container>");
    zip.add("book.opf",
            "<package version=\"2.0\"><metadata><dc:title>Zwei</dc:title></metadata><manifest>"
            "<item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>"
            "<item id=\"a\" href=\"a.html\" media-type=\"application/xhtml+xml\"/>"
            "<item id=\"n\" href=\"notes.html\" media-type=\"application/xhtml+xml\"/>"
            "<item id=\"b\" href=\"b.html\" media-type=\"application/xhtml+xml\"/></manifest>"
            + std::string(spineTag) + "<itemref idref=\"a\"/><itemref idref=\"n\" linear=\"no\"/><itemref idref=\"b\"/></spine></package>");
    zip.add("toc.ncx", "<ncx><navMap><navPoint><navLabel><text>Anfang</text></navLabel><content src=\"a.html\"/></navPoint>"
                       "<navPoint><navLabel><text>Ende</text></navLabel><content src=\"b.html#x\"/></navPoint></navMap></ncx>");
    zip.add("a.html", "<p>A</p>");
    zip.add("notes.html", "<p>N</p>");
    zip.add("b.html", "<p>B</p>");
    StringSource source(zip.build());
    Epub epub;
    TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(source));
    TEST_ASSERT_EQUAL_STRING("Zwei", epub.title().c_str());
    TEST_ASSERT_EQUAL_size_t(2, epub.chapters().size());
    TEST_ASSERT_EQUAL_STRING("Anfang", epub.chapters()[0].title.c_str());
    TEST_ASSERT_EQUAL_STRING("Ende", epub.chapters()[1].title.c_str());
  }
}

void test_epub_refuses_copy_protection_but_not_font_obfuscation() {
  Epub epub;
  StringSource rights(ziptest::smallEpub(1, true, "META-INF/rights.xml", "<rights/>"));
  TEST_ASSERT_EQUAL(Epub::Error::Protected, epub.open(rights));
  StringSource aes(ziptest::smallEpub(1, true, "META-INF/encryption.xml",
                                      "<encryption><EncryptedData><EncryptionMethod "
                                      "Algorithm=\"http://www.w3.org/2001/04/xmlenc#aes128-cbc\"/></EncryptedData></encryption>"));
  TEST_ASSERT_EQUAL(Epub::Error::Protected, epub.open(aes));
  StringSource fonts(ziptest::smallEpub(1, true, "META-INF/encryption.xml",
                                        "<encryption><EncryptedData><EncryptionMethod "
                                        "Algorithm=\"http://www.idpf.org/2008/embedding\"/></EncryptedData></encryption>"));
  TEST_ASSERT_EQUAL(Epub::Error::None, epub.open(fonts));
}

void test_epub_refuses_what_is_not_one() {
  Epub epub;
  StringSource notZip("not a zip at all, just words in a file that someone named .epub");
  TEST_ASSERT_EQUAL(Epub::Error::NotEpub, epub.open(notZip));
  StringSource noContainer(ZipBuilder().add("mimetype", "application/epub+zip").build());
  TEST_ASSERT_EQUAL(Epub::Error::NotEpub, epub.open(noContainer));
  StringSource unreadable(ziptest::smallEpub(), true);
  TEST_ASSERT_EQUAL(Epub::Error::Unreadable, epub.open(unreadable));
  ZipBuilder empty;
  empty.add("META-INF/container.xml", "<container><rootfiles><rootfile full-path=\"p.opf\"/></rootfiles></container>");
  empty.add("p.opf", "<package><metadata><dc:title>Leer</dc:title></metadata><manifest/><spine/></package>");
  StringSource noChapters(empty.build());
  TEST_ASSERT_EQUAL(Epub::Error::NoChapters, epub.open(noChapters));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_inflate_reads_a_stored_block);
  RUN_TEST(test_inflate_reads_dynamic_codes_with_back_references);
  RUN_TEST(test_inflate_reads_fixed_codes);
  RUN_TEST(test_inflate_refuses_a_stream_cut_short);
  RUN_TEST(test_inflate_refuses_the_reserved_block_type);
  RUN_TEST(test_inflate_stops_at_the_limit);
  RUN_TEST(test_inflate_survives_random_damage);
  RUN_TEST(test_zip_lists_and_reads_stored_and_deflated_entries);
  RUN_TEST(test_zip_refuses_what_is_not_one);
  RUN_TEST(test_zip_opened_again_keeps_nothing_of_the_last);
  RUN_TEST(test_zip_refuses_zip64_encryption_and_other_methods);
  RUN_TEST(test_zip_keeps_to_the_limit);
  RUN_TEST(test_zip_bounds_what_it_reads_by_the_file_and_the_sizes);
  RUN_TEST(test_inflate_stream_holds_a_bounded_amount);
  RUN_TEST(test_inflate_a_copy_put_into_another_stream_goes_on_from_its_place);
  RUN_TEST(test_epub_reads_a_long_chapter_in_parts_that_join_to_the_whole);
  RUN_TEST(test_epub_reaches_a_far_part_step_by_step_and_goes_back_cheaply);
  RUN_TEST(test_epub_refuses_a_chapter_beyond_its_limit);
  RUN_TEST(test_epub_refuses_a_book_of_too_many_parts);
  RUN_TEST(test_epub_bounds_the_bytes_of_its_paths);
  RUN_TEST(test_epub_does_not_trust_a_size_the_data_cannot_have);
  RUN_TEST(test_epub_the_time_to_open_grows_with_the_entries_and_not_their_square);
  RUN_TEST(test_epub_a_name_given_twice_is_the_first);
  RUN_TEST(test_epub_packed_data_that_unpacks_to_nothing_is_bounded);
  RUN_TEST(test_epub_a_part_that_cannot_be_reached_is_said_without_reading_again);
  RUN_TEST(test_epub_reads_title_language_chapters_and_their_titles);
  RUN_TEST(test_epub_titles_from_an_ncx_and_a_spine_that_skips_extras);
  RUN_TEST(test_epub_refuses_copy_protection_but_not_font_obfuscation);
  RUN_TEST(test_epub_refuses_what_is_not_one);
  return UNITY_END();
}
