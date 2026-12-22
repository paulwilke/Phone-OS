#pragma once

// The book reader's page (D-83).
//
//   the shelf      the books, the one read last on top, each with how far it is read; Select or a tap opens one
//                  where it was left. Books with the same title say their file names (Shelf::labels)
//   a book         a page of text, justified and hyphenated (Layout.h), the whole height between the status bar and
//                  the soft keys. The status bar says the book's title and how far it is read instead of the network,
//                  the date and the battery (the battery stays when it is low; statusTitle()). Next page: Space,
//                  the microphone key (Down) or a tap on the lower two thirds of the page; previous page: the $ key
//                  (Up) or a tap on the upper third. Until the first turn of a visit the status bar names the keys
//                  instead of the title and the progress. Back ("Books") returns to the shelf; Select is the soft key "Options": a
//                  larger or smaller text and the contents. No arrow buttons: the page itself is the place to tap
//   the options    Larger text, Smaller text, Contents (a book with chapter titles)
//   the contents   the chapters by their titles; Select goes to the start of one
//
// Each page turn is a partial refresh of the panel and every tenth a full one, as everywhere on the device. During
// school time the shelf says so instead of showing the books.

#include <string>
#include <vector>

#include "apps/AppView.h"
#include "apps/reader/Reader.h"
#include "i18n/Translator.h"
#include "ui/ListView.h"

namespace apps {
namespace reader {

class ReaderView : public View {
public:
  static constexpr int kMargin = 6;   // left and right of the text column

  ReaderView(Reader& reader, i18n::Translator& translator) : reader_(reader), t_(translator) {}

  void enter() override;
  void leave() override;
  void draw(ui::Display& display, const ui::Rect& area) override;
  ui::SoftKeys keys() override;
  ui::StatusTitle statusTitle() override;
  bool input(const ui::Input& input, const ui::Rect& area) override;
  // A page is read for longer than the device waits before it locks: an open book keeps it unlocked for up to
  // ten minutes after the last key or tap, then it locks as everywhere else (D-83).
  static constexpr uint32_t kAwakeWhileReadingMs = 10 * 60 * 1000;
  bool keepsAwake() const override;
  std::vector<ui::Rect> targets(const ui::Rect& area) override;

  // "37 %" in the language's way.
  std::string percent(uint16_t perMille);
  // The text column and the line under it, for an area of the frame.
  static ui::Rect column(const ui::Rect& area);
  // The part of a book's page a tap turns back with, the upper third; the rest, two thirds, turns on (D-83).
  static ui::Rect backZone(const ui::Rect& area);

private:
  uint32_t lastInputMs_ = 0;
  bool keysHint_ = false;   // the status bar names the keys: from the start of the visit to the first turn
  enum class Page : uint8_t { Shelf, Book, Options, Contents };

  void rebuild();
  ui::Rect listArea(const ui::Rect& area);
  std::string notice();
  std::string title();
  void drawBook(ui::Display& display, const ui::Rect& area);
  void choose(size_t row);
  void turn(bool forward);

  Reader& reader_;
  i18n::Translator& t_;
  Page page_ = Page::Shelf;
  ui::ListView list_;
  std::vector<std::string> names_;     // the shelf's books in the order of the list
  std::vector<size_t> chapters_;       // the contents' chapters in the order of the list
  std::vector<int> options_;           // the options in the order of the list
};

}  // namespace reader
}  // namespace apps
