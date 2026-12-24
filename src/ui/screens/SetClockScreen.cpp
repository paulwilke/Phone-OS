#include "ui/screens/SetClockScreen.h"

#include <string_view>

#include "ui/Fonts.h"
#include "ui/Keypad.h"
#include "ui/Shapes.h"
#include "ui/Symbols.h"
#include "ui/Text.h"
#include "ui/Wording.h"

namespace ui {

namespace {

constexpr int kNoteLines = 3;   // the room under the field, the longest note of the shipped languages
constexpr size_t kDeleteKey = keypad::kKeys - 1;

const char* const kKeys[keypad::kKeys] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "", "0", symbol::kBackspace};

// What the line above the field asks for, by the pairs of digits typed so far.
const char* const kParts[SetClockScreen::kDigits / 2] = {"set-clock.day", "set-clock.month", "set-clock.year", "set-clock.hour",
                                                         "set-clock.minute"};

}  // namespace

int SetClockScreen::number(size_t at) const { return (digits_[at] - '0') * 10 + (digits_[at + 1] - '0'); }

AppCore::State::WallClock SetClockScreen::typed() const {
  if (!complete()) return {};
  if (number(6) > 23 || number(8) > 59) return {};
  return AppCore::wallClockOn(2000 + number(4), number(2), number(0), number(6) * 60 + number(8));
}

std::string SetClockScreen::field() const {
  std::string out = "__.__.20__ __:__";
  static constexpr size_t kPlaces[kDigits] = {0, 1, 3, 4, 8, 9, 11, 12, 14, 15};
  for (size_t i = 0; i < digits_.size(); ++i) out[kPlaces[i]] = digits_[i];
  return out;
}

void SetClockScreen::append(char c) {
  if (c >= '0' && c <= '9' && !complete()) digits_ += c;
}

void SetClockScreen::deleteLast() {
  if (!digits_.empty()) digits_.pop_back();
}

Rect SetClockScreen::fieldRect(const Rect& area) const {
  const int title = font(FontSize::Small).lineHeight() + 2;
  return {area.x + 2, area.y + title, area.w - 4, font(FontSize::Text).lineHeight() + 6};
}

std::vector<Rect> SetClockScreen::keyRects(const Rect& area) const {
  return keypad::rects(area, fieldRect(area).bottom() + 2 + kNoteLines * font(FontSize::Small).lineHeight());
}

void SetClockScreen::draw(Display& display, const Rect& area) {
  const Font& small = font(FontSize::Small);
  const AppCore::State::WallClock wall = typed();
  text::draw(display, small, area.x + 4, area.y,
             t().get(wall.known ? "set-clock.check" : complete() ? "set-clock.wrong" : kParts[digits_.size() / 2]));

  const Rect box = fieldRect(area);
  shapes::outlineRoundRect(display, box, 6);
  const std::string words = field();
  const Font& body = font(FontSize::Text);
  const Font& use = text::width(body, words) <= box.w - 8 ? body : small;
  text::drawCentered(display, use, box, box.y + (box.h - use.lineHeight()) / 2, words);

  int y = box.bottom() + 2;
  const auto line = [&](const std::string& note) {
    for (std::string_view part : text::wrap(small, note, area.w - 12)) {
      text::draw(display, small, area.x + 6, y, part);
      y += small.lineHeight();
    }
  };
  if (wall.known) {
    line(wording::weekdayName(wall, t()));
    line(wording::dateLine(wall, t()));
  } else if (context().app.profile().radioAvailable()) {
    line(t().get("set-clock.care"));
  }

  keypad::draw(display, keyRects(area), kKeys);
}

SoftKeys SetClockScreen::keys() {
  SoftKeys keys;
  keys.back = t().get(digits_.empty() ? "key.back" : "key.delete");
  if (typed().known) keys.action = t().get("key.set");
  return keys;
}

std::vector<Rect> SetClockScreen::targets(const Rect& area) {
  std::vector<Rect> out = keyRects(area);
  out.erase(out.begin() + 9);   // the place without a key
  return out;
}

bool SetClockScreen::onInput(const Input& input, const Rect& area) {
  if (input.kind == Input::Kind::Text) {
    if (input.character < 0x80) append(static_cast<char>(input.character));
    return true;
  }
  if (input.kind == Input::Kind::Touch) {
    const std::vector<Rect> rects = keyRects(area);
    for (size_t i = 0; i < rects.size(); ++i) {
      if (!*kKeys[i] || !rects[i].contains(input.x, input.y)) continue;
      if (i == kDeleteKey) deleteLast();
      else append(kKeys[i][0]);
      return true;
    }
    return false;
  }
  if (input.isKey(Key::Select)) {
    const AppCore::State::WallClock wall = typed();
    // Refused only when a better time came while this one was typed: then there is nothing left to do here either.
    if (wall.known) {
      app().setClockByHand(wall);
      nav().back();
    }
    return true;
  }
  if (input.isKey(Key::Back)) {
    if (digits_.empty()) nav().back();
    else deleteLast();
    return true;
  }
  return false;
}

}  // namespace ui
