#pragma once

// An open book (D-83): its chapters as flows, read one at a time from the reader's folder.
//
//   EPUB   the chapters of the spine (Epub.h), each in its parts: a long chapter is several "chapters" here,
//          the first with the chapter's title in the contents.
//   text   a .txt file cut into parts of about kTextPart bytes at line ends, so that a long novel in one file still
//          opens and turns quickly; a part is read only when it is shown.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "apps/Services.h"
#include "apps/reader/Epub.h"
#include "apps/reader/Flow.h"
#include "apps/reader/Zip.h"

namespace apps {
namespace reader {

enum class BookError : uint8_t {
  None,
  Unreadable,   // the card gave no bytes
  NotEpub,      // a damaged EPUB, or not one
  Protected,    // copy protection
  Empty,        // no text in it
  TooLarge,     // a chapter too large to unpack
};

// A file of the folder as bytes at offsets.
class FolderSource : public ByteSource {
public:
  FolderSource(Folder& folder, std::string name) : folder_(folder), name_(std::move(name)) {}
  int64_t size() override;
  bool read(uint64_t offset, size_t n, std::string& out) override;

private:
  Folder& folder_;
  std::string name_;
  int64_t size_ = -2;   // -2: not asked yet
};

class Book {
public:
  virtual ~Book() = default;
  virtual size_t chapterCount() const = 0;
  // A chapter's share of the whole book, in any unit; the sum of all is the book.
  virtual uint64_t weight(size_t chapter) const = 0;
  virtual std::string chapterTitle(size_t chapter) const = 0;
  // A chapter of the book's own, not a further part of one: only these are in the contents.
  virtual bool startsChapter(size_t) const { return true; }
  // Gets ready to read `chapter` with at most about `budget` bytes of work now, and takes what it spent off
  // `budget`. True once chapter() costs no more than the chapter itself; false while more passes of the loop are
  // needed (far into a long EPUB chapter).
  virtual bool prepare(size_t, uint64_t&) { return true; }
  // The language of the text, as a tag ("de", "cs-CZ"); empty when the book does not say.
  virtual std::string language() const = 0;
  virtual BookError chapter(size_t index, std::string& flow) = 0;
};

class EpubBook : public Book {
public:
  EpubBook(Folder& folder, const std::string& name) : source_(folder, name) {}
  BookError open();
  const std::string& title() const { return epub_.title(); }
  size_t chapterCount() const override { return sections_.size(); }
  uint64_t weight(size_t chapter) const override;
  std::string chapterTitle(size_t chapter) const override;
  bool startsChapter(size_t chapter) const override { return chapter < sections_.size() && sections_[chapter].part == 0; }
  bool prepare(size_t chapter, uint64_t& budget) override;
  std::string language() const override { return epub_.language(); }
  BookError chapter(size_t index, std::string& flow) override;

private:
  struct Section {
    size_t chapter;
    size_t part;
  };
  FolderSource source_;
  Epub epub_;
  std::vector<Section> sections_;
};

class TextBook : public Book {
public:
  static constexpr uint64_t kTextPart = 32 * 1024;
  static constexpr size_t kSample = 64 * 1024;   // read to decide the encoding and the line ends

  TextBook(Folder& folder, const std::string& name) : source_(folder, name) {}
  BookError open();
  // The first line of the text when it is short enough to be its title; empty otherwise.
  const std::string& firstLine() const { return firstLine_; }
  size_t chapterCount() const override { return parts_; }
  uint64_t weight(size_t chapter) const override;
  std::string chapterTitle(size_t) const override { return std::string(); }
  std::string language() const override { return std::string(); }
  BookError chapter(size_t index, std::string& flow) override;

private:
  // Where part `index` starts: the first byte after a line end at or after index * kTextPart.
  bool partStart(size_t index, uint64_t& at);

  FolderSource source_;
  uint64_t size_ = 0;
  size_t parts_ = 0;
  flow::TextStyle style_;
  std::string firstLine_;
  bool utf16PartStart(uint64_t nominal, const std::string& window, uint64_t& at) const;
};

// "book.epub" and "book.txt", in any case.
bool isEpubName(const std::string& name);
bool isTextName(const std::string& name);

}  // namespace reader
}  // namespace apps
