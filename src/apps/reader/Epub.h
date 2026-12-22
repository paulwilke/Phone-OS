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

#include "apps/reader/Zip.h"

namespace apps {
namespace reader {

class Epub {
public:
  // One XHTML file, unpacked. With its flow, the lines and the chapter before, a chapter of this size takes up to
  // about four times as much memory at its peak: a quarter of the 8 MB of PSRAM (docs/apps/reader.md).
  static constexpr size_t kMaxChapter = 512u * 1024u;
  static constexpr size_t kMaxPackage = 1024u * 1024u;        // the container, the package, the contents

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
    std::string path;    // inside the archive
    uint32_t size = 0;   // unpacked bytes: the share of the book this chapter is
    std::string title;   // from the table of contents; empty when it does not name the chapter
  };

  // Reads the directory, the package and the table of contents. The source must outlive the Epub.
  Error open(ByteSource& source);

  const std::string& title() const { return title_; }
  const std::string& language() const { return language_; }   // dc:language, "de", "cs-CZ", ...; may be empty
  const std::vector<Chapter>& chapters() const { return chapters_; }

  // A chapter as a flow, into `out` (replaced).
  Error chapter(size_t index, std::string& out);

private:
  Error package();
  void contents(const std::string& path, bool nav);

  Zip zip_;
  std::string title_;
  std::string language_;
  std::vector<Chapter> chapters_;
};

}  // namespace reader
}  // namespace apps
