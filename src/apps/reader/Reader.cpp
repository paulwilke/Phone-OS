#include "apps/reader/Reader.h"

#include "apps/reader/Hyphenator.h"
#include "ui/Fonts.h"

#include <algorithm>

namespace apps {
namespace reader {

namespace {

const char* errorName(BookError e) {
  switch (e) {
    case BookError::None: return "no error";
    case BookError::Unreadable: return "the card gave no bytes";
    case BookError::NotEpub: return "not a readable EPUB";
    case BookError::Protected: return "copy protected";
    case BookError::Empty: return "no text";
    case BookError::TooLarge: return "a chapter is too large";
  }
  return "?";
}

ui::FontSize bodyFont(int size) {
  return size <= 0 ? ui::FontSize::BookSmall : size == 1 ? ui::FontSize::Text : ui::FontSize::BookLarge;
}

// The small size's lines two pixels further apart than its font has them, 22 instead of 20 (the owner on the
// device, 2026-12-22: "a little close together"). The column of 234 pixels holds 10 lines instead of 11; one pixel
// would have kept 11 but spread them too little to see.
int bodyLeading(int size) { return size <= 0 ? 2 : 0; }

}  // namespace

void Reader::enter() {
  // Before anything is read: the shelf's scan and the titles of new books read files nobody checked.
  services_.running("reader", true);
  visible_ = true;
  shelf_.scan();
  schoolTime_ = services_.conditions().schoolTime;
  if (!reopen_.empty() && !schoolTime_) open(reopen_);
  reopen_.clear();
}

void Reader::leave() {
  visible_ = false;
  if (book_) {
    reopen_ = name_;
    close();
  }
  shelf_.save();
  services_.running("reader", false);
}

void Reader::poll(uint32_t nowMs) {
  nowMs_ = nowMs;
  if (!visible_) return;
  schoolTime_ = services_.conditions().schoolTime;
  if (schoolTime_ && book_) {
    close();
    services_.log("Reader: school time began, the book was closed");
  }
  if (book_ && waiting_) {
    // The next step on the way to a part far into a chapter.
    ++waitPasses_;
    const bool failed = waitFailed_;
    const bool fallback = waitFallback_;
    const bool opening = waitOpening_;
    bool shown = show(waitChapter_, waitDirection_);
    skipped_ = skipped_ || (shown && !waiting_ && failed);
    if (!waiting_) {
      if (shown)
        services_.log("Reader: reached after " + std::to_string(waitPasses_) + " passes of the loop, " +
                      std::to_string(services_.uptimeMs() - waitStartMs_) + " ms");
      if (!shown && fallback && error_ != BookError::Unreadable) {
        waitFallback_ = false;   // the start is the last try, also when it has to wait
        wantOffset_ = 0;
        shown = show(0, 1);
        skipped_ = shown;
      }
      if (!shown && !waiting_ && opening) notOpened();
    }
  }
  if (!book_) findTitle();
  if (shelf_.dirty() && nowMs - savedMs_ >= kSaveEveryMs) {
    shelf_.save();
    savedMs_ = nowMs;
  }
}

// One book a pass is looked into for its title, so that a shelf of many new books never holds up the loop. An EPUB
// is marked as looked into, and that is saved, before it is opened: a damaged one that brought the device down
// would otherwise be opened again at every visit of the shelf. When the mark cannot be saved the title waits until
// the child opens the book.
void Reader::findTitle() {
  for (ShelfBook& b : shelf_.books()) {
    if (b.titleKnown) continue;
    // By name: a save may sort the shelf (when it takes a state file found late), after which `b` is another book.
    const std::string name = b.name;
    std::string title;
    if (b.epub) {
      b.titleKnown = true;
      shelf_.markDirty();
      if (!shelf_.save()) return;
      // On the heap: a book with its archive and stream is large for the loop task's stack.
      auto book = std::make_unique<EpubBook>(folder_, name);
      if (book->open() == BookError::None) title = book->title();
    } else {
      auto book = std::make_unique<TextBook>(folder_, name);
      if (book->open() == BookError::None) title = book->firstLine();
    }
    ShelfBook* entry = shelf_.find(name);
    if (!entry) return;
    entry->title = title;
    entry->titleKnown = true;
    shelf_.markDirty();
    return;
  }
}

std::string Reader::label() const {
  const std::vector<ShelfBook>& books = shelf_.books();
  for (size_t i = 0; i < books.size(); ++i)
    if (books[i].name == name_) return Shelf::labels(books)[i];
  return title_;
}

bool Reader::open(const std::string& name) {
  close();
  error_ = BookError::None;
  openError_ = BookError::None;
  if (schoolTime_) return false;
  ShelfBook* entry = shelf_.find(name);
  if (!entry) return false;
  std::unique_ptr<Book> book;
  std::string title;
  if (entry->epub) {
    auto epub = std::make_unique<EpubBook>(folder_, name);
    error_ = epub->open();
    title = epub->title();
    book = std::move(epub);
  } else {
    auto text = std::make_unique<TextBook>(folder_, name);
    error_ = text->open();
    title = text->firstLine();
    book = std::move(text);
  }
  if (error_ != BookError::None) {
    services_.log(std::string("Reader: a book could not be opened: ") + errorName(error_));
    return false;
  }
  if (!title.empty()) entry->title = title;
  entry->titleKnown = true;
  book_ = std::move(book);
  name_ = name;
  title_ = entry->title.empty() ? Shelf::displayName(name) : entry->title;
  language_ = book_->language().empty() ? interfaceLanguage_ : book_->language();
  // Where it was left; a chapter that no longer exists or has no text starts the book again.
  const size_t chapter = entry->chapter < book_->chapterCount() ? entry->chapter : 0;
  wantOffset_ = chapter == entry->chapter ? entry->offset : 0;
  wantLast_ = false;
  shelf_.touch(*entry);   // sorts the shelf: `entry` points elsewhere from here on
  // Where it was left, or the next chapter that can be read; else from the start.
  bool shown = show(chapter, 1);
  if (waiting_) {
    waitFallback_ = true;
    waitOpening_ = true;
    return true;
  }
  if (!shown && chapter > 0 && error_ != BookError::Unreadable) {
    // Nothing from its place on can be read: from the start, saying that a part is left out.
    wantOffset_ = 0;
    shown = show(0, 1);
    skipped_ = shown;
    if (waiting_) {
      waitOpening_ = true;
      return true;
    }
  }
  if (!shown) {
    notOpened();
    return false;
  }
  return true;
}

// ", stack left N bytes": the room the loop's stack had at its fullest so far, where the host measures it.
std::string Reader::stackNote() {
  const int32_t left = services_.stackLeft();
  return left < 0 ? std::string() : ", stack left " + std::to_string(left) + " bytes";
}

// The book could be read nowhere: it is closed, saying the strongest error met since open().
void Reader::notOpened() {
  if (error_ == BookError::None) error_ = openError_ != BookError::None ? openError_ : BookError::Empty;
  services_.log(std::string("Reader: a book could not be opened: ") + errorName(error_));
  book_.reset();
}

bool Reader::show(size_t chapter, int direction) {
  const bool resuming = waiting_;
  waiting_ = false;
  error_ = BookError::None;
  skipped_ = false;
  bool failed = false;
  // The work of this call, the way to far parts and the parts that failed together: a book of many damaged parts is
  // passed a step a pass, like a long way to one part.
  uint64_t budget = kStepBytes;
  for (;;) {
    if (budget == 0 || !book_->prepare(chapter, budget)) {
      if (!resuming) {
        waitStartMs_ = services_.uptimeMs();
        waitPasses_ = 0;
      }
      waiting_ = true;
      waitChapter_ = chapter;
      waitDirection_ = direction;
      waitFailed_ = waitFailed_ || failed;
      return true;
    }
    if (load(chapter)) {
      skipped_ = failed;
      waitFailed_ = false;
      waitFallback_ = false;
      waitOpening_ = false;
      ensureLayout();
      return true;
    }
    if (error_ == BookError::Unreadable) break;   // the card did not answer: stay, and say so
    if (error_ != BookError::None) failed = true;
    // A failed try costs about the part it read, at least a little, so that the tries a call makes are bounded.
    const uint64_t cost = std::max<uint64_t>(book_->weight(chapter), kStepBytes / 32);
    budget = cost >= budget ? 0 : budget - cost;
    if (direction == 0) break;
    if (direction > 0) {
      // Damaged data: the rest of that chapter of the book lies behind it and is passed over without reading.
      const bool damaged = error_ == BookError::NotEpub || error_ == BookError::TooLarge;
      size_t next = chapter + 1;
      while (damaged && next < book_->chapterCount() && !book_->startsChapter(next)) ++next;
      if (next >= book_->chapterCount()) break;
      chapter = next;
      wantOffset_ = 0;
      wantLast_ = false;
    } else {
      if (chapter == 0) break;
      --chapter;
      wantLast_ = true;
    }
  }
  waitFailed_ = false;
  return false;
}

void Reader::close() {
  if (!book_) return;
  remember();
  book_.reset();
  flow_.clear();
  flow_.shrink_to_fit();
  layout_.clear();
  laidOut_ = false;
  waiting_ = false;
  waitFailed_ = false;
  waitFallback_ = false;
  waitOpening_ = false;
  skipped_ = false;
  shelf_.save();
  savedMs_ = nowMs_;
}

// Reads a chapter; false (and the page shown stays as it is) when it cannot be read or has no text. A chapter is
// a part of a long one at most (Epub.h), so its text and the lines of the one shown fit together.
bool Reader::load(size_t chapter) {
  const uint32_t started = services_.uptimeMs();
  std::string flow;
  const BookError e = book_->chapter(chapter, flow);
  if (e != BookError::None || flow.empty()) {
    if (e != BookError::None) {
      error_ = e;
      // A damaged part outweighs an empty one met later (in another pass, or at the start the book falls back to).
      if (e != BookError::Unreadable && (openError_ == BookError::None || openError_ == BookError::Empty)) openError_ = e;
      services_.log("Reader: chapter " + std::to_string(chapter + 1) + " could not be read: " + errorName(e));
    }
    return false;
  }
  layout_.clear();
  flow_ = std::move(flow);
  chapter_ = chapter;
  laidOut_ = false;
  page_ = 0;
  readMs_ = services_.uptimeMs() - started;
  logLayout_ = true;
  return true;
}

Layout::Hyphenate Reader::hyphenator() const {
  const HyphenLanguage language = hyphenLanguage(language_);
  if (language == HyphenLanguage::None) return Layout::Hyphenate();
  return [language](std::u32string_view letters) { return hyphenate(language, letters); };
}

void Reader::ensureLayout() {
  if (laidOut_ || !book_ || waiting_ || width_ <= 0 || height_ <= 0) return;
  const uint32_t started = services_.uptimeMs();
  Layout::Style style;
  style.body = &ui::font(bodyFont(shelf_.textSize()));
  style.heading = &ui::font(ui::FontSize::Tile);
  style.width = width_;
  style.height = height_;
  style.leading = bodyLeading(shelf_.textSize());
  layout_.build(flow_, style, hyphenator());
  laidOut_ = true;
  page_ = wantLast_ ? layout_.pageCount() - 1 : layout_.pageOf(wantOffset_);
  wantLast_ = false;
  if (logLayout_) {
    // How long a chapter takes on the device: read over USB from system.log (open point 52).
    services_.log("Reader: chapter " + std::to_string(chapter_ + 1) + " of " + std::to_string(book_->chapterCount()) +
                  ": " + std::to_string(flow_.size()) + " bytes of text read in " + std::to_string(readMs_) +
                  " ms, laid out in " + std::to_string(services_.uptimeMs() - started) + " ms, " +
                  std::to_string(layout_.pageCount()) + " pages" + stackNote());
    logLayout_ = false;
  }
  remember();
}

void Reader::setArea(int width, int height) {
  if (width == width_ && height == height_) return;
  if (laidOut_ && !waiting_) wantOffset_ = layout_.pageStart(page_);   // waiting: the place being reached stays
  width_ = width;
  height_ = height;
  laidOut_ = false;
}

void Reader::setTextSize(int size) {
  if (laidOut_ && !waiting_) wantOffset_ = layout_.pageStart(page_);
  shelf_.setTextSize(size);
  laidOut_ = false;
}

bool Reader::next() {
  if (!book_ || waiting_) return false;
  ensureLayout();
  if (page_ + 1 < layout_.pageCount()) {
    ++page_;
    clearError();   // what the page says is about this turn, not an older one
    remember();
    return true;
  }
  if (chapter_ + 1 >= book_->chapterCount()) {
    clearError();
    return false;
  }
  wantOffset_ = 0;
  wantLast_ = false;
  return show(chapter_ + 1, 1);
}

bool Reader::previous() {
  if (!book_ || waiting_) return false;
  ensureLayout();
  if (page_ > 0) {
    --page_;
    clearError();
    remember();
    return true;
  }
  if (chapter_ == 0) {
    clearError();
    return false;
  }
  wantLast_ = true;
  return show(chapter_ - 1, -1);
}

bool Reader::atEnd() {
  if (!book_ || waiting_) return false;
  ensureLayout();
  if (page_ + 1 < layout_.pageCount()) return false;
  // Chapters after this one may all be empty (an index page without text is rare, but the end is the end).
  return chapter_ + 1 >= book_->chapterCount();
}

bool Reader::goToChapter(size_t chapter) {
  if (!book_ || waiting_ || chapter >= book_->chapterCount()) return false;
  wantOffset_ = 0;
  wantLast_ = false;
  return show(chapter, 1);
}

std::vector<std::string> Reader::contents() const {
  std::vector<std::string> out;
  if (!book_) return out;
  for (size_t c = 0; c < book_->chapterCount(); ++c)
    out.push_back(book_->startsChapter(c) ? book_->chapterTitle(c) : std::string());
  return out;
}

uint16_t Reader::perMille() {
  if (!book_) return 0;
  ensureLayout();
  if (atEnd()) return 1000;
  uint64_t total = 0, before = 0;
  for (size_t c = 0; c < book_->chapterCount(); ++c) {
    total += book_->weight(c);
    if (c < chapter_) before += book_->weight(c);
  }
  if (total == 0) return 0;
  // The first page of a chapter is its start, even when its first line does not start at its first byte.
  const uint64_t within = flow_.empty() || page_ == 0 ? 0 : book_->weight(chapter_) * layout_.pageStart(page_) / flow_.size();
  const uint64_t value = (before + within) * 1000 / total;
  return (uint16_t)(value > 999 ? 999 : value);
}

const Layout& Reader::layout() {
  ensureLayout();
  return layout_;
}

size_t Reader::page() {
  ensureLayout();
  return page_;
}

void Reader::remember() {
  if (!book_ || !laidOut_ || waiting_) return;
  ShelfBook* entry = shelf_.find(name_);
  if (!entry) return;
  const uint32_t offset = layout_.pageStart(page_);
  const uint16_t perMilleNow = perMille();
  if (entry->chapter == chapter_ && entry->offset == offset && entry->perMille == perMilleNow) return;
  entry->chapter = (uint32_t)chapter_;
  entry->offset = offset;
  entry->perMille = perMilleNow;
  shelf_.markDirty();
}

}  // namespace reader
}  // namespace apps
