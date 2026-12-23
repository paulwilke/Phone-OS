#pragma once

// An EPUB book (D-83): its title, language and chapters, and one chapter at a time as a flow (Flow.h).
//
// The way through the book follows Draftling's reader, which Inkdeck uses (https://github.com/clackups/draftling,
// MIT): META-INF/container.xml names the package, the package's spine gives the chapters in reading order, the
// navigation document (EPUB 3) or the NCX (EPUB 2) their titles. A book with copy protection (Adobe's or another
// shop's) is recognised and refused with its own error, not shown as garbage.

#include <cstdint>
#include <string>
#include <vector>

#include "apps/reader/Flow.h"
#include "apps/reader/Inflate.h"
#include "apps/reader/Zip.h"

namespace apps {
namespace reader {

// A chapter is read in parts: unpacked and converted a piece at a time, the flow of one part kept (kPart to
// twice that of the XHTML each), so that a whole novel in one XHTML file reads like one of many chapters, with the
// memory of a part. The parts are cut where the XHTML reaches part * size / parts, at the next paragraph of the
// flow, so they are the same at every reading. The stream stays where the last part ended: the next part costs
// only itself. To go back, the stream goes on from the nearest of a few copies made on the way (kMarks a
// chapter), or from the chapter's start.
class Epub {
public:
  Epub() = default;
  // A chapter's path is a view of the archive's names: not copied.
  Epub(const Epub&) = delete;
  Epub& operator=(const Epub&) = delete;

  // One XHTML file, unpacked: the largest a chapter may be (a whole Bible is about 5 MB). What it costs is the time
  // to reach a part far into it the first time (prepare()), never more memory.
  static constexpr uint64_t kMaxChapter = 8u * 1024u * 1024u;
  static constexpr size_t kPart = 128u * 1024u;
  static constexpr size_t kMarks = 8;
  // Packed bytes a part may take beyond its unpacked size and an eighth of it (deflate's most for data that does not
  // compress, with block headers): more is damaged data, refused before it is all read.
  static constexpr size_t kPackedSlack = 32u * 1024u;
  static constexpr size_t kMaxPackage = 1024u * 1024u;        // the container, the package, the contents
  // The most parts a book may have, all its chapters together, and the most spine and manifest entries (a novel of
  // 8 MB in one file has 64 parts; a compilation of a web novel 5000 chapters and more): a package that names one
  // large file thousands of times, or holds a hundred thousand empty items, would otherwise take the memory. A
  // book over it is refused as damaged.
  static constexpr size_t kMaxSections = 16384;
  // The longest path of a file in the book, and all the manifest's paths together: paths are made from the
  // package's folder and each item's href, so a long folder would be copied into every item.
  static constexpr size_t kMaxPath = 1024;
  static constexpr size_t kMaxPaths = 2u * 1024u * 1024u;

  enum class Error : uint8_t {
    None,
    Unreadable,   // the card gave no bytes
    NotEpub,      // not a ZIP, or no package in it
    Protected,    // copy protection
    NoChapters,
    TooLarge,     // a chapter larger than kMaxChapter
    Broken,       // a chapter's data is damaged or compressed in a way an EPUB does not use
  };

  struct Chapter {
    std::string_view path;   // inside the archive: the name of its entry, kept once by the archive
    uint32_t size = 0;   // unpacked bytes: the share of the book this chapter is
    bool plausible = true;   // the data can unpack to that size (Zip::plausible); else one part, refused
    std::string title;   // from the table of contents; empty when it does not name the chapter
  };

  // Reads the directory, the package and the table of contents. The source must outlive the Epub.
  Error open(ByteSource& source);

  const std::string& title() const { return title_; }
  const std::string& language() const { return language_; }   // dc:language, "de", "cs-CZ", ...; may be empty
  const std::vector<Chapter>& chapters() const { return chapters_; }

  // The parts of a chapter: its size over kPart, at least one; one for a chapter over kMaxChapter, which part()
  // refuses.
  size_t parts(size_t chapter) const;
  // Where part `part` starts in the chapter's XHTML; parts(chapter) gives its size.
  uint64_t partStart(size_t chapter, size_t part) const;
  // Unpacks and converts at most about `budget` bytes of XHTML towards part `part` of `chapter`. True once
  // reading the part costs no more than the part itself, or when it cannot be read: part() then says why, at once,
  // without reading the way to it again in one call.
  bool prepare(size_t chapter, size_t part, uint64_t budget, uint64_t* spentOut = nullptr);
  // A part of a chapter as a flow, into `out` (replaced).
  Error part(size_t chapter, size_t part, std::string& out);
  // A whole chapter as a flow, into `out` (replaced): all its parts.
  Error chapter(size_t index, std::string& out);

private:
  // A place in the stream of a chapter: at the start of part `part`.
  struct Cursor {
    InflateStream inflate;
    flow::XhtmlFlow flow;
    std::string raw;      // XHTML unpacked and not converted yet
    uint64_t at = 0;      // XHTML converted
    size_t part = 0;
  };

  Error package();
  void contents(const std::string& path, bool nav);
  Error start(size_t chapter);
  Error seek(size_t chapter, size_t part);
  // Reads the part the cursor is at, into `sink` (nullptr: away), and stops at the start of the next.
  Error step(std::string* sink);

  Zip zip_;
  size_t live_ = SIZE_MAX;   // the chapter the cursor is in
  Cursor cursor_;
  // What prepare() found on the way to a part that cannot be read, for part() to give.
  struct Failed {
    size_t chapter = SIZE_MAX;
    size_t part = 0;
    Error error = Error::None;
  };
  Failed failed_;
  std::vector<Cursor> marks_;
  std::string title_;
  std::string language_;
  std::vector<Chapter> chapters_;
};

}  // namespace reader
}  // namespace apps
