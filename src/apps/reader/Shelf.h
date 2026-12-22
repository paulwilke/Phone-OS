#pragma once

// The reader's bookshelf (D-83): the books in its folder, their titles, where each was left, and the text size.
//
// What the reader remembers is one small file in the same folder, kStateFile, written through the card's safe
// write: a line per book with its name, its size, the chapter and the byte offset of the page it was left at, how
// far it was read, when it was read last (a counter, not a time: the clock may be unknown) and its title, so that a
// book does not have to be opened again to show the shelf. A book whose size changed starts again at the
// beginning: it is not the same book any more. The line of a book the folder no longer has is dropped when the
// book is gone from the card (asked by name: a listing that a card cut short does not drop it).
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
  uint8_t missed = 0;        // listings in a row that did not show it (in memory only)
};

class Shelf {
public:
  static constexpr const char* kStateFile = "reader.pos";
  static constexpr size_t kMaxBooks = 300;
  static constexpr int kSizes = 3;          // small, medium, large
  static constexpr int kDefaultSize = 1;

  // After this many visits at which the state file could not be read it is written anew from what the shelf
  // holds: a file that can never be read (a bad block) must not stop the places from being saved for good.
  static constexpr int kUnreadableVisits = 3;
  // A book's line goes from the state file only after this many listings in a row did not show it and the card
  // does not give its size: a card that cuts a listing short and refuses a size answers like a card without the
  // book, and one such answer must not cost a place.
  static constexpr int kMissedListings = 3;

  Shelf(Folder& folder, Services& services) : folder_(folder), services_(services) {}

  // Reads the folder, and the state file the first time. The books come in the order of the shelf: the one read last
  // first, then the ones never read by title, without regard to case.
  //
  // What the shelf holds is never thrown away by a card that does not answer: a listing that fails leaves the shelf
  // as it is; once the state file has been read, a later scan takes the places from memory (they are as new as the
  // file or newer, when a save was refused), and the file is read again only while it could not be read. Whether
  // there is a state file is asked of the card by its name, not taken from the listing, which a card may cut short;
  // and a book missing from a listing keeps its place in memory for when it is listed again. A state file that
  // cannot be read (tried three times) is never written over: save() refuses until a scan has read it, so a refused
  // read costs the places of this visit at most, never the saved ones; after kUnreadableVisits such visits it is
  // written anew, and the log says so. A state file the scan found nowhere (not listed, no size, no text) is asked
  // for once more by the first save before it is written: a card may have refused all three. When it is there
  // after all, the shelf takes its places, but for the books opened in this visit and a size chosen in it.
  void scan();
  std::vector<ShelfBook>& books() { return books_; }
  const std::vector<ShelfBook>& books() const { return books_; }
  ShelfBook* find(const std::string& name);

  int textSize() const { return size_; }
  void setTextSize(int size);

  // The book was opened: it goes to the top.
  void touch(ShelfBook& book);
  // Writes the state file when something changed. False when the card refused it (it stays to be written), and
  // while the file the card has could not be read (see scan()).
  bool save();
  bool dirty() const { return dirty_; }
  void markDirty() { dirty_ = true; }

  // The name a book is shown by when it has no title: the file name without its extension, '_' as a space, and
  // letters a Mac writes in two parts (an 'a' and a combining diaeresis) joined into one.
  static std::string displayName(const std::string& fileName, bool withExtension = false);
  // A file name as a book's name: the display name with '-' as a space too and a capital first letter
  // ("gedichte.txt" is "Gedichte"); "ae", "oe" and "ue" stay as typed. Blank for a name of dashes or underscores
  // only ("-.txt"); labels() then keeps the title and puts the file name in brackets.
  static std::string fileTitle(const std::string& fileName);
  // The row of each book on the shelf, in the order of `books`: its title (its display name without one). Among two
  // or more books with the same title, case aside (a poem's title, the first line of gedichte.txt and the title of
  // erlkoenig.txt), a book whose file is not named after its title (case, accents, spaces and dashes aside; "oe" for
  // an o with umlaut too) is shown by its file's name (fileTitle): the poem's title and "Gedichte". Books that still
  // have the same name say their title and their file name without its extension in brackets: "Title (anthology)",
  // with it when only the extension tells them apart: "Title (max.epub)"; one among them without a title shows its
  // whole file name. A title no other book has is shown as it is. (The owner, 2026-12-22: the title with
  // "(gedichte)" read as a story called "gedichte".)
  static std::vector<std::string> labels(const std::vector<ShelfBook>& books);

private:
  void sort();
  bool load(std::vector<ShelfBook>& saved);
  // The books' records in memory, the newest of each name.
  void remember();
  void adopt(std::vector<ShelfBook>& saved);

  Folder& folder_;
  Services& services_;
  std::vector<ShelfBook> books_;
  // Every book's record, the ones a listing left out too: from the state file, and as they changed since.
  std::vector<ShelfBook> known_;
  int unreadableVisits_ = 0;
  int size_ = kDefaultSize;
  uint32_t counter_ = 0;
  bool dirty_ = false;
  bool loaded_ = false;   // the state file was read, or the folder had none: the places in memory are the truth
  bool absentSeen_ = false;   // the scan found no state file, and nothing was written since
  // While absentSeen_: the books opened in this visit and whether the size was chosen, which keep this visit's
  // values when the file turns up after all; everything else comes from the file.
  std::vector<std::string> moved_;
  bool sizeChosen_ = false;
  // The places the file had, when it turned up, for books opened in this visit that this visit had not read as
  // far: they stay the books' places until this visit reads past them (a book opened at its start because its
  // place was not known yet).
  std::vector<ShelfBook> deeper_;
};

}  // namespace reader
}  // namespace apps
