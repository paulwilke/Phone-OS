#pragma once

// The reader's bookshelf (D-82): the books in its folder, their titles, where each was left, and the text size.
//
// What the reader remembers is one small file in the same folder, kStateFile, written through the card's safe
// write: a line per book with its name, its size, the chapter and the byte offset of the page it was left at, how
// far it was read, when it was read last (a counter, not a time: the clock may be unknown) and its title, so that a
// book does not have to be opened again to show the shelf. A book whose size changed starts again at the
// beginning: it is not the same book any more. Lines of books that are no longer in the folder are dropped.
//
//   reader 1
//   size 1
//   book <TAB> name <TAB> bytes <TAB> chapter <TAB> offset <TAB> per mille <TAB> last read <TAB> title

#include <cstdint>
#include <string>
#include <vector>

#include "apps/Services.h"

namespace apps {
namespace reader {

struct ShelfBook {
  std::string name;          // the file name in the folder
  int64_t bytes = 0;
  bool epub = false;
  std::string title;         // empty until known
  bool titleKnown = false;   // the book was looked into (a text file may have no title line)
  uint32_t chapter = 0;
  uint32_t offset = 0;
  uint16_t perMille = 0;     // how far it was read, 0 to 1000
  uint32_t lastRead = 0;     // 0: never opened
};

class Shelf {
public:
  static constexpr const char* kStateFile = "reader.pos";
  static constexpr size_t kMaxBooks = 300;
  static constexpr int kSizes = 3;          // small, medium, large
  static constexpr int kDefaultSize = 1;

  explicit Shelf(Folder& folder) : folder_(folder) {}

  // Reads the folder and the state file. The books come in the order of the shelf: the one read last first, then
  // the ones never read by title, without regard to case.
  void scan();
  std::vector<ShelfBook>& books() { return books_; }
  ShelfBook* find(const std::string& name);

  int textSize() const { return size_; }
  void setTextSize(int size);

  // The book was opened: it goes to the top.
  void touch(ShelfBook& book);
  // Writes the state file when something changed. False when the card refused it (it stays to be written).
  bool save();
  bool dirty() const { return dirty_; }
  void markDirty() { dirty_ = true; }

  // The name a book is shown by when it has no title: the file name without its extension, '_' as a space, and
  // letters a Mac writes in two parts (an 'a' and a combining diaeresis) joined into one.
  static std::string displayName(const std::string& fileName);

private:
  void sort();
  void load(std::vector<ShelfBook>& saved);

  Folder& folder_;
  std::vector<ShelfBook> books_;
  int size_ = kDefaultSize;
  uint32_t counter_ = 0;
  bool dirty_ = false;
};

}  // namespace reader
}  // namespace apps
