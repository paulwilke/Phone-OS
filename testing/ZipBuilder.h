#pragma once

// allow-non-english: the small EPUB is a German book.
// ZIP archives made in a test, for the book reader's EPUB code (D-83): entries stored or compressed with DEFLATE's
// fixed codes (every byte a literal), and a byte source over a string. No CRC is written: the reader does not
// check it, an EPUB's text is checked by reading it.

#include <cstdint>
#include <string>
#include <vector>

#include "apps/reader/Zip.h"

namespace ziptest {

// Raw DEFLATE, one final block with the fixed codes, every byte a literal; with `distance`, every run of at least
// three bytes that repeats those `distance` bytes before it is a back reference (as far back as 32 KB, which is
// what a reader must keep of what it unpacked).
inline std::string deflateFixed(const std::string& data, size_t distance = 0) {
  std::string out;
  uint32_t bits = 0;
  int count = 0;
  auto put = [&](uint32_t value, int n) {   // LSB first
    for (int i = 0; i < n; ++i) {
      bits |= ((value >> i) & 1u) << count;
      if (++count == 8) {
        out += (char)bits;
        bits = 0;
        count = 0;
      }
    }
  };
  auto code = [&](uint32_t value, int n) {   // a Huffman code goes MSB first
    for (int i = n - 1; i >= 0; --i) put((value >> i) & 1u, 1);
  };
  auto literalOrLength = [&](uint32_t v) {
    if (v < 144) code(0x30 + v, 8);
    else if (v < 256) code(0x190 + (v - 144), 9);
    else if (v < 280) code(v - 256, 7);
    else code(0xC0 + (v - 280), 8);
  };
  static const uint16_t kLengthBase[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                         31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const uint8_t kLengthExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                         2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const uint16_t kDistanceBase[] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                           193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static const uint8_t kDistanceExtra[] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                           6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
  put(1, 1);   // final block
  put(1, 2);   // fixed codes
  for (size_t i = 0; i < data.size();) {
    size_t length = 0;
    if (distance && distance <= 32768 && i >= distance)
      while (length < 258 && i + length < data.size() && data[i + length] == data[i + length - distance]) ++length;
    if (length < 3) {
      literalOrLength((unsigned char)data[i++]);
      continue;
    }
    int l = 28;
    while (kLengthBase[l] > length) --l;
    literalOrLength(257 + l);
    put((uint32_t)(length - kLengthBase[l]), kLengthExtra[l]);
    int d = 29;
    while (kDistanceBase[d] > distance) --d;
    code((uint32_t)d, 5);
    put((uint32_t)(distance - kDistanceBase[d]), kDistanceExtra[d]);
    i += length;
  }
  code(0, 7);   // end of block
  if (count) out += (char)bits;
  return out;
}

struct ZipEntryOptions {
  bool deflate = false;
  bool encrypted = false;
  uint16_t method = 0xFFFF;   // 0xFFFF: from `deflate`
  // Sizes the directory gives instead of the true ones (a damaged or crafted directory); -1: the true ones.
  int64_t directoryPacked = -1;
  int64_t directorySize = -1;
  size_t repeatDistance = 0;   // with `deflate`: back references to this far before (deflateFixed())
};

class ZipBuilder {
public:
  using Options = ZipEntryOptions;

  ZipBuilder& add(const std::string& name, const std::string& data, Options options = {}) {
    const bool deflate = options.deflate;
    const std::string packed = deflate ? deflateFixed(data, options.repeatDistance) : data;
    Item item{name, (uint16_t)(options.method != 0xFFFF ? options.method : deflate ? 8 : 0), options.encrypted,
              (uint32_t)packed.size(), (uint32_t)data.size(), (uint32_t)body_.size(),
              options.directoryPacked >= 0 ? (uint32_t)options.directoryPacked : (uint32_t)packed.size(),
              options.directorySize >= 0 ? (uint32_t)options.directorySize : (uint32_t)data.size()};
    u32(body_, 0x04034b50);
    u16(body_, 20);
    u16(body_, item.encrypted ? 1 : 0);
    u16(body_, item.method);
    u32(body_, 0);   // time and date
    u32(body_, 0);   // CRC
    u32(body_, item.packed);
    u32(body_, item.size);
    u16(body_, (uint16_t)name.size());
    u16(body_, 0);
    body_ += name;
    body_ += packed;
    items_.push_back(item);
    return *this;
  }

  // The archive, with `comment` after the end record. `zip64` marks the directory as one of ZIP64.
  std::string build(const std::string& comment = "", bool zip64 = false) const {
    std::string out = body_;
    const uint32_t dirStart = (uint32_t)out.size();
    for (const Item& item : items_) {
      u32(out, 0x02014b50);
      u16(out, 20);
      u16(out, 20);
      u16(out, item.encrypted ? 1 : 0);
      u16(out, item.method);
      u32(out, 0);
      u32(out, 0);
      u32(out, item.directoryPacked);
      u32(out, item.directorySize);
      u16(out, (uint16_t)item.name.size());
      u16(out, 0);
      u16(out, 0);
      u16(out, 0);
      u16(out, 0);
      u32(out, 0);
      u32(out, item.local);
      out += item.name;
    }
    const uint32_t dirSize = (uint32_t)out.size() - dirStart;
    u32(out, 0x06054b50);
    u16(out, 0);
    u16(out, 0);
    u16(out, zip64 ? 0xFFFF : (uint16_t)items_.size());
    u16(out, zip64 ? 0xFFFF : (uint16_t)items_.size());
    u32(out, dirSize);
    u32(out, dirStart);
    u16(out, (uint16_t)comment.size());
    out += comment;
    return out;
  }

private:
  struct Item {
    std::string name;
    uint16_t method;
    bool encrypted;
    uint32_t packed;
    uint32_t size;
    uint32_t local;
    uint32_t directoryPacked;
    uint32_t directorySize;
  };
  static void u16(std::string& s, uint16_t v) {
    s += (char)(v & 0xFF);
    s += (char)(v >> 8);
  }
  static void u32(std::string& s, uint32_t v) {
    u16(s, (uint16_t)(v & 0xFFFF));
    u16(s, (uint16_t)(v >> 16));
  }
  std::string body_;
  std::vector<Item> items_;
};

// A byte source over a string; `unreadable` makes it give nothing, as a card that fails.
class StringSource : public apps::reader::ByteSource {
public:
  explicit StringSource(std::string data, bool unreadable = false) : data_(std::move(data)), unreadable_(unreadable) {}
  int64_t size() override { return unreadable_ ? -1 : (int64_t)data_.size(); }
  bool read(uint64_t offset, size_t n, std::string& out) override {
    if (unreadable_ || offset > data_.size() || n > data_.size() - offset) return false;
    out.assign(data_, (size_t)offset, n);
    ++reads;
    bytes += n;
    if (n > largestRead) largestRead = n;
    return true;
  }
  int reads = 0;
  uint64_t bytes = 0;   // all bytes given
  size_t largestRead = 0;

private:
  std::string data_;
  bool unreadable_;
};

// A small EPUB 3: a title page and `chapters` chapters, each a heading and a paragraph, with a nav document.
inline std::string smallEpub(int chapters = 2, bool deflate = true, const std::string& extraName = "",
                             const std::string& extraData = "") {
  ZipBuilder zip;
  zip.add("mimetype", "application/epub+zip");
  zip.add("META-INF/container.xml",
          "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
          "<rootfiles><rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles>"
          "</container>",
          {deflate});
  std::string manifest = "<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>";
  std::string spine;
  std::string nav = "<nav epub:type=\"toc\"><ol>";
  for (int i = 1; i <= chapters; ++i) {
    const std::string n = std::to_string(i);
    manifest += "<item id=\"c" + n + "\" href=\"text/c" + n + ".xhtml\" media-type=\"application/xhtml+xml\"/>";
    spine += "<itemref idref=\"c" + n + "\"/>";
    nav += "<li><a href=\"text/c" + n + ".xhtml\">Kapitel " + n + "</a></li>";
    zip.add("OEBPS/text/c" + n + ".xhtml",
            "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>x</title><style>p{}</style></head><body>"
            "<h2>Kapitel " + n + "</h2><p>Text des Kapitels " + n + " mit &auml; und &#x201E;Zitat&#x201C;.</p>"
            "</body></html>",
            {deflate});
  }
  nav += "</ol></nav>";
  zip.add("OEBPS/content.opf",
          "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\">"
          "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Ein kleines Buch</dc:title>"
          "<dc:language>de-DE</dc:language></metadata><manifest>" + manifest + "</manifest><spine>" + spine +
              "</spine></package>",
          {deflate});
  zip.add("OEBPS/nav.xhtml", "<html xmlns:epub=\"http://www.idpf.org/2007/ops\"><body>" + nav + "</body></html>", {deflate});
  if (!extraName.empty()) zip.add(extraName, extraData, {deflate});
  return zip.build();
}

// An EPUB 3 whose chapters have the given bodies (the XHTML inside <body>), each stored with its own options.
// `wrap` false: each body is the whole file, not the inside of <body>. With `titles`, a nav document names the
// chapters.
inline std::string epubWithChapters(const std::vector<std::string>& bodies,
                                    const std::vector<ZipEntryOptions>& options = {}, bool wrap = true,
                                    const std::vector<std::string>& titles = {}) {
  ZipBuilder zip;
  zip.add("mimetype", "application/epub+zip");
  zip.add("META-INF/container.xml",
          "<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
          "<rootfiles><rootfile full-path=\"content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles>"
          "</container>");
  std::string manifest, spine;
  std::string nav = "<nav epub:type=\"toc\"><ol>";
  if (!titles.empty())
    manifest += "<item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/>";
  for (size_t i = 0; i < bodies.size(); ++i) {
    const std::string n = std::to_string(i + 1);
    manifest += "<item id=\"c" + n + "\" href=\"c" + n + ".xhtml\" media-type=\"application/xhtml+xml\"/>";
    spine += "<itemref idref=\"c" + n + "\"/>";
    if (i < titles.size()) nav += "<li><a href=\"c" + n + ".xhtml\">" + titles[i] + "</a></li>";
    zip.add("c" + n + ".xhtml",
            wrap ? "<html xmlns=\"http://www.w3.org/1999/xhtml\"><body>" + bodies[i] + "</body></html>" : bodies[i],
            i < options.size() ? options[i] : ZipEntryOptions{});
  }
  zip.add("content.opf",
          "<?xml version=\"1.0\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\">"
          "<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>Kapitel</dc:title>"
          "<dc:language>de</dc:language></metadata><manifest>" + manifest + "</manifest><spine>" + spine +
              "</spine></package>");
  if (!titles.empty())
    zip.add("nav.xhtml", "<html xmlns:epub=\"http://www.idpf.org/2007/ops\"><body>" + nav + "</ol></nav></body></html>");
  return zip.build();
}

}  // namespace ziptest
