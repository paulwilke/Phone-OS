#include "apps/reader/ReaderView.h"

#include "ui/Fonts.h"
#include "ui/PageTitle.h"
#include "ui/Text.h"

namespace apps {
namespace reader {

namespace {

constexpr int kInset = 4;
constexpr int kTop = 4;   // above the first line of a page

enum Option : int { Larger, Smaller, Contents };

}  // namespace

std::string ReaderView::percent(uint16_t perMille) { return t_.get("reader.percent", {{"percent", perMille / 10}}); }

ui::Rect ReaderView::column(const ui::Rect& area) {
  return {area.x + kLeft, area.y + kTop, area.w - kLeft - kMargin, area.h - 2 * kTop};
}

ui::StatusTitle ReaderView::statusTitle() {
  if (page_ != Page::Book || !reader_.isOpen()) return {};
  ui::StatusTitle title;
  // The keys' hint has the bar to itself, so that it is whole beside a low battery in every language.
  if (keysHint_) {
    title.left = t_.get("reader.keys");
    return title;
  }
  title.left = reader_.label();   // the name it has on the shelf
  title.right = reader_.atEnd() ? t_.get("reader.the-end") : percent(reader_.perMille());
  return title;
}

ui::Rect ReaderView::backZone(const ui::Rect& area) { return {area.x, area.y, area.w, area.h / 3}; }

void ReaderView::enter() {
  lastInputMs_ = reader_.nowMs();
  keysHint_ = true;
  reader_.setInterfaceLanguage(t_.language());
  reader_.enter();
  page_ = reader_.isOpen() ? Page::Book : Page::Shelf;
  list_.resetSelection();
}

void ReaderView::leave() {
  reader_.leave();
  page_ = Page::Shelf;
}

std::string ReaderView::notice() {
  if (reader_.schoolTime()) return t_.get("reader.school-time");
  if (reader_.skipped()) return t_.get("reader.error.skipped");
  switch (reader_.lastError()) {
    case BookError::Unreadable: return t_.get("reader.error.unreadable");
    case BookError::NotEpub: return t_.get("reader.error.not-epub");
    case BookError::Protected: return t_.get("reader.error.protected");
    case BookError::Empty: return t_.get("reader.error.empty");
    case BookError::TooLarge: return t_.get("reader.error.too-large");
    case BookError::None: break;
  }
  if (page_ == Page::Shelf && reader_.shelf().books().empty()) return t_.get("reader.empty");
  return std::string();
}

std::string ReaderView::title() {
  switch (page_) {
    case Page::Options: return t_.get("reader.options");
    case Page::Contents: return t_.get("reader.contents");
    case Page::Shelf: case Page::Book: break;
  }
  return t_.get("reader.title");
}

void ReaderView::rebuild() {
  std::vector<ui::ListItem> items;
  switch (page_) {
    case Page::Shelf:
      names_.clear();
      if (!reader_.schoolTime()) {
        const std::vector<ShelfBook>& books = reader_.shelf().books();
        const std::vector<std::string> labels = Shelf::labels(books);
        for (size_t i = 0; i < books.size(); ++i) {
          const ShelfBook& b = books[i];
          std::string text = labels[i];
          if (b.lastRead) text += "  " + percent(b.perMille);
          items.push_back({text, true});
          names_.push_back(b.name);
        }
      }
      break;
    case Page::Options: {
      options_ = {Larger, Smaller};
      bool titled = false;
      for (const std::string& c : reader_.contents()) titled = titled || !c.empty();
      if (titled && reader_.chapterCount() > 1) options_.push_back(Contents);
      for (int o : options_)
        items.push_back({t_.get(o == Larger ? "reader.larger" : o == Smaller ? "reader.smaller" : "reader.contents"), false});
      break;
    }
    case Page::Contents: {
      chapters_.clear();
      const std::vector<std::string> contents = reader_.contents();
      for (size_t c = 0; c < contents.size(); ++c) {
        if (contents[c].empty()) continue;   // a cover or a title page without an entry of its own
        items.push_back({contents[c], true});
        chapters_.push_back(c);
      }
      break;
    }
    case Page::Book: break;
  }
  const size_t selected = list_.selected();
  list_.setItems(std::move(items));
  list_.select(selected);
}

// The title and the notice; the list takes the rest.
ui::Rect ReaderView::listArea(const ui::Rect& area) {
  int top = ui::pageTitleHeight(area, title());
  const std::string line = page_ == Page::Shelf ? notice() : std::string();
  if (!line.empty())
    top += (int)ui::text::wrap(ui::font(ui::FontSize::Small), line, area.w - 2 * kInset).size() *
               ui::font(ui::FontSize::Small).lineHeight() + 2;
  return {area.x, area.y + top, area.w, area.h - top};
}

void ReaderView::draw(ui::Display& display, const ui::Rect& area) {
  if (page_ == Page::Book && !reader_.isOpen()) page_ = Page::Shelf;   // school time closed it
  if (page_ == Page::Book) return drawBook(display, area);
  rebuild();
  int y = area.y + ui::drawPageTitle(display, area, title());
  if (page_ == Page::Shelf) {
    const std::string line = notice();   // the lines below are views into it
    const ui::Font& small = ui::font(ui::FontSize::Small);
    for (std::string_view part : ui::text::wrap(small, line, area.w - 2 * kInset)) {
      ui::text::draw(display, small, area.x + kInset, y, part);
      y += small.lineHeight();
    }
  }
  list_.draw(display, listArea(area));
}

void ReaderView::drawBook(ui::Display& display, const ui::Rect& area) {
  const ui::Rect col = column(area);
  reader_.setArea(col.w, col.h);
  const ui::Font& small = ui::font(ui::FontSize::Small);
  if (reader_.waiting()) {
    // A part far into a long chapter is being reached, a step every pass of the loop.
    const std::string line = t_.get("reader.opening");
    int y = col.y + col.h / 3;
    for (std::string_view part : ui::text::wrap(small, line, col.w)) {
      ui::text::drawCentered(display, small, col, y, part);
      y += small.lineHeight();
    }
  } else {
    const Layout& layout = reader_.layout();
    layout.drawPage(display, reader_.page(), col.x, col.y);
  }
  // What went wrong with the last turn, over the foot of the page, until the next turn.
  const std::string said = reader_.waiting() ? std::string() : notice();
  if (!said.empty()) {
    const std::vector<std::string_view> lines = ui::text::wrap(small, said, col.w - 2 * kInset);
    const int h = (int)lines.size() * small.lineHeight() + 2 * kInset;
    const int top = col.y + col.h - h;
    display.fillRect({col.x - 2, top - 2, col.w + 4, h + 2}, false);
    display.fillRect({col.x - 2, top - 2, col.w + 4, 1}, true);
    int y = top + kInset;
    for (std::string_view part : lines) {
      ui::text::draw(display, small, col.x + kInset, y, part);
      y += small.lineHeight();
    }
  }
}

ui::SoftKeys ReaderView::keys() {
  ui::SoftKeys keys;
  if (page_ == Page::Book && reader_.isOpen()) {
    keys.back = t_.get("reader.title");
    keys.action = t_.get("reader.options");   // no arrows: too small for a finger, the page's two zones turn
    return keys;
  }
  rebuild();
  keys.back = t_.get("key.back");
  if (list_.count()) keys.action = t_.get("key.choose");
  keys.scroll = list_.count() > 1;
  return keys;
}

std::vector<ui::Rect> ReaderView::targets(const ui::Rect& area) {
  if (page_ == Page::Book && reader_.isOpen()) {
    const ui::Rect back = backZone(area);
    return {back, {area.x, area.y + back.h, area.w, area.h - back.h}};
  }
  rebuild();
  return list_.targets(listArea(area));
}

void ReaderView::turn(bool forward) {
  keysHint_ = false;
  if (forward) reader_.next();
  else reader_.previous();
}

void ReaderView::choose(size_t row) {
  switch (page_) {
    case Page::Shelf:
      if (row < names_.size() && reader_.open(names_[row])) page_ = Page::Book;
      return;
    case Page::Options:
      if (row >= options_.size()) return;
      if (options_[row] == Larger || options_[row] == Smaller) {
        reader_.setTextSize(reader_.textSize() + (options_[row] == Larger ? 1 : -1));
        page_ = Page::Book;
      } else {
        page_ = Page::Contents;
        list_.resetSelection();
      }
      return;
    case Page::Contents:
      if (row < chapters_.size()) reader_.goToChapter(chapters_[row]);
      page_ = Page::Book;
      return;
    case Page::Book: return;
  }
}

bool ReaderView::keepsAwake() const {
  return page_ == Page::Book && reader_.isOpen() && reader_.nowMs() - lastInputMs_ < kAwakeWhileReadingMs;
}

bool ReaderView::input(const ui::Input& input, const ui::Rect& area) {
  lastInputMs_ = reader_.nowMs();
  if (page_ == Page::Book && reader_.isOpen()) {
    if (input.isKey(ui::Key::Back)) {
      reader_.close();
      page_ = Page::Shelf;
      list_.resetSelection();
      return true;
    }
    if (input.kind == ui::Input::Kind::Text && input.character == ' ') {
      turn(true);
    } else if (input.isKey(ui::Key::Shift)) {
      turn(false);
    } else if (input.isKey(ui::Key::Select)) {
      // Select is the soft key "Options", pressed or tapped: the frame gives both alike.
      page_ = Page::Options;
      list_.resetSelection();
    } else if (input.kind == ui::Input::Kind::Touch) {
      turn(!backZone(area).contains(input.x, input.y));
    } else {
      return false;
    }
    return true;
  }
  if (input.isKey(ui::Key::Back)) {
    reader_.clearError();
    if (page_ == Page::Shelf) return false;   // the frame leaves the page
    page_ = Page::Book;   // from the options or the contents, back to the page that was read
    list_.resetSelection();
    return true;
  }
  rebuild();
  bool chosen = false;
  const bool used = list_.handle(input, listArea(area), &chosen);
  if (chosen) choose(list_.selected());
  return used || chosen;
}

}  // namespace reader
}  // namespace apps
