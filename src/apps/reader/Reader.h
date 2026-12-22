#pragma once

// The book reader's logic (D-83): the shelf, the open book, its pages and the place in it. No words and no drawing
// of its own (ReaderView), no device (apps::Folder, apps::Services).
//
// The owner's rules (2026-12-21): the books are .txt and .epub files in /books on the card, put there with a
// computer; the reader is off until the parents switch it on; school time ends reading and refuses it, as it does
// a recording (D-77). The place in every book is kept: when the page is left (a call, the lock, the home key) and
// at least every minute while reading, so an empty battery costs at most a minute of reading.
//
// Opening the page again opens the book that was open when it was left, at the same page.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "apps/Services.h"
#include "apps/reader/Book.h"
#include "apps/reader/Layout.h"
#include "apps/reader/Shelf.h"

namespace apps {
namespace reader {

class Reader {
public:
  static constexpr uint32_t kSaveEveryMs = 60000;
  // The work of one pass of the loop on the way to a part far into a long chapter: so much XHTML unpacked and
  // converted, a fraction of a second on the device, so that a call still rings while a book opens.
  static constexpr uint64_t kStepBytes = 512 * 1024;

  Reader(Folder& folder, Services& services) : folder_(folder), services_(services), shelf_(folder, services) {}

  // The interface's language ("de"): text files say nothing about theirs, and are hyphenated in this one.
  void setInterfaceLanguage(const std::string& code) { interfaceLanguage_ = code; }

  // The page became the visible one, or stopped being it.
  void enter();
  void leave();
  // Every pass of the loop: school time, the titles of new books (one a pass), the minute's save.
  void poll(uint32_t nowMs);

  bool schoolTime() const { return schoolTime_; }
  uint32_t nowMs() const { return nowMs_; }   // the time of the last poll
  Shelf& shelf() { return shelf_; }

  // Opens a book of the shelf where it was left. On failure the shelf stays and lastError() says why.
  bool open(const std::string& name);
  // Back to the shelf; the place is saved.
  void close();
  bool isOpen() const { return book_ != nullptr; }
  BookError lastError() const { return error_; }
  // The last turn went past a part of the book that could not be read (lastError() says why).
  bool skipped() const { return skipped_; }
  void clearError() {
    error_ = BookError::None;
    skipped_ = false;
  }
  // A part far into a long chapter is being reached, a step every pass of the loop; nothing to show yet.
  bool waiting() const { return waiting_; }

  // The text column the pages are laid out for. A change lays the chapter out again at the same place.
  void setArea(int width, int height);
  int textSize() const { return shelf_.textSize(); }
  void setTextSize(int size);

  // Turns a page, into the next or previous chapter at its ends, past chapters that cannot be read (skipped() then
  // says so). False when there is none, while waiting(), and when the card did not answer (lastError()).
  bool next();
  bool previous();
  bool atEnd();   // the last page of the last chapter

  // The open book.
  const std::string& title() const { return title_; }
  // Its name as the shelf shows it (Shelf::labels): gedichte.txt, whose title is that of another book, is "Gedichte".
  std::string label() const;
  size_t chapter() const { return chapter_; }
  size_t chapterCount() const { return book_ ? book_->chapterCount() : 0; }
  std::vector<std::string> contents() const;   // the chapter titles; empty for a chapter without one
  bool goToChapter(size_t chapter);
  uint16_t perMille();   // how far the book is read, 0 to 1000
  const Layout& layout();
  size_t page();

private:
  // Shows `chapter` at wantOffset_ (or its last page after a step back), or the first one after it (`direction`
  // 1) or before it (-1) that can be read; 0: only that one. True when one is shown or is being reached.
  bool show(size_t chapter, int direction);
  void notOpened();
  std::string stackNote();
  bool load(size_t chapter);
  void ensureLayout();
  void remember();
  void findTitle();
  Layout::Hyphenate hyphenator() const;

  Folder& folder_;
  Services& services_;
  Shelf shelf_;
  std::string interfaceLanguage_;
  bool visible_ = false;
  bool schoolTime_ = false;
  std::string reopen_;   // the book that was open when the page was left
  uint32_t nowMs_ = 0;
  uint32_t savedMs_ = 0;

  std::unique_ptr<Book> book_;
  std::string name_;
  std::string title_;
  std::string language_;
  BookError error_ = BookError::None;
  BookError openError_ = BookError::None;   // the strongest error met since open(): what a book that does not open says
  size_t chapter_ = 0;
  std::string flow_;
  Layout layout_;
  bool laidOut_ = false;
  uint32_t wantOffset_ = 0;
  bool wantLast_ = false;   // after a step back into the chapter before: its last page
  bool skipped_ = false;
  // On the way to a part far into a chapter (show() goes on in poll()).
  bool waiting_ = false;
  size_t waitChapter_ = 0;
  int waitDirection_ = 0;
  bool waitFailed_ = false;     // a chapter was skipped on the way
  bool waitFallback_ = false;   // opening a book: when nothing from its place on can be read, from its start
  bool waitOpening_ = false;    // opening a book, nothing shown yet: when the wait ends without a page, it closes
  uint32_t waitStartMs_ = 0;
  int waitPasses_ = 0;
  // How long the chapter shown last took to read, for the log line of its layout.
  uint32_t readMs_ = 0;
  bool logLayout_ = false;
  size_t page_ = 0;
  int width_ = 0;
  int height_ = 0;
};

}  // namespace reader
}  // namespace apps
