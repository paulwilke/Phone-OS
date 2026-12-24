#include "ui/screens/EmergencyModeScreen.h"

#include <string_view>

#include "ui/Fonts.h"
#include "ui/PageTitle.h"
#include "ui/Shapes.h"
#include "ui/Text.h"

namespace ui {

namespace {

constexpr int kFieldInset = 12;   // from the edge of the page to the letters in the field

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// A paragraph of fixed words from `y` on, without the lines that would reach below `limit`. The words are a parameter,
// so that the lines, which are views into them, live as long as they are drawn.
void paragraph(Display& display, const Font& font, const Rect& area, int y, int limit, const std::string& words) {
  for (std::string_view line : text::wrap(font, words, area.w - kFieldInset)) {
    if (y + font.lineHeight() > limit) return;
    text::draw(display, font, area.x + 6, y, line);
    y += font.lineHeight();
  }
}

int heightOf(const Font& font, const Rect& area, const std::string& words) {
  return static_cast<int>(text::wrap(font, words, area.w - kFieldInset).size()) * font.lineHeight();
}

}  // namespace

std::string EmergencyModeScreen::title() { return t().get(on() ? "emergency-mode.title-on" : "emergency-mode.title"); }

Rect EmergencyModeScreen::below(const Rect& area) {
  const int header = pageTitleHeight(area, title());
  return {area.x, area.y + header, area.w, area.h - header};
}

// The catalog's word, if it can be typed into the field. A catalog on the card may have one that cannot (an accent, two
// words): then the English one, or nobody could switch the mode on in that language.
std::string EmergencyModeScreen::word() {
  const std::string word = t().get("emergency-mode.word");
  bool letters = !word.empty() && word.size() <= kMaxLetters;
  for (char c : word) letters = letters && lower(c) >= 'a' && lower(c) <= 'z';
  return letters ? word : "emergency";
}

bool EmergencyModeScreen::matches() {
  const std::string word = this->word();
  if (word.size() != typed_.size()) return false;
  for (size_t i = 0; i < word.size(); ++i)
    if (lower(word[i]) != lower(typed_[i])) return false;
  return true;
}

void EmergencyModeScreen::rebuild() {
  const AppCore::State::EmergencyModeState& mode = state().emergencyMode;
  const auto onOff = [&](bool value) { return t().get(value ? "option.on" : "option.off"); };
  const char* modem = !state().cellularEnabled ? "option.off" : state().registered ? "net.connected" : "emergency-mode.searching";
  const bool radioFailed = mode.radioFailed && !state().radioAttached;   // an SOS may have started it since
  rows_.setRows({
      {t().get("emergency-mode.radio"), radioFailed ? t().get("emergency-mode.radio-failed") : onOff(mode.radio || state().emergencyRadio)},
      {t().get("emergency-mode.modem"), t().get(modem)},
      {t().get("emergency-mode.search", {{"n", static_cast<int>(mode.searchMinutes)}}), onOff(mode.search)},
      {t().get("emergency-mode.gps"), onOff(mode.gps)},
      {t().get("emergency-mode.end"), t().get(endArmed_ ? "settings.power-off-again" : "settings.power-off-press")},
  });
}

void EmergencyModeScreen::draw(Display& display, const Rect& area) {
  drawPageTitle(display, area, title());
  if (!on()) {
    drawForm(display, below(area));
    return;
  }
  rebuild();
  rows_.draw(display, below(area));
}

// What has to be done stands at the foot of the page, whole in every language; the explanation has the room above it.
void EmergencyModeScreen::drawForm(Display& display, const Rect& area) {
  const Font& small = font(FontSize::Small);
  const Font& body = font(FontSize::Text);
  const Rect field{area.x + 6, area.bottom() - body.lineHeight() - 18, area.w - 12, body.lineHeight() + 8};
  shapes::outlineRoundRect(display, field, 6);
  text::drawCentered(display, body, field, field.y + 4, typed_ + (matches() ? "" : "_"));
  const int wordY = field.y - 6 - body.lineHeight();
  const std::string word = this->word();
  text::drawCentered(display, body, area, wordY, std::string_view(word).substr(0, text::fit(body, word, field.w)));
  const std::string type = t().get("emergency-mode.type");
  const int typeY = wordY - 4 - heightOf(small, area, type);
  paragraph(display, small, area, typeY, wordY, type);
  paragraph(display, small, area, area.y + 2, typeY, t().get("emergency-mode.about"));
}

SoftKeys EmergencyModeScreen::keys() {
  SoftKeys keys;
  if (on()) {
    keys.back = t().get("key.back");
    keys.scroll = true;
    keys.action = t().get("key.change");
    return keys;
  }
  keys.back = t().get(typed_.empty() ? "key.back" : "key.delete");
  if (matches()) keys.action = t().get("emergency-mode.switch-on");
  return keys;
}

std::vector<Rect> EmergencyModeScreen::targets(const Rect& area) {
  if (!on()) return {};
  rebuild();
  return rows_.targets(below(area));
}

bool EmergencyModeScreen::formInput(const Input& input, const Rect& area) {
  if (input.kind == Input::Kind::Text) {
    const uint32_t c = input.character;
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    // No more letters than the field shows: the widest are wider than the longest word needs.
    if (letter && typed_.size() < kMaxLetters &&
        text::width(font(FontSize::Text), typed_ + static_cast<char>(c) + "_") <= area.w - 2 * kFieldInset)
      typed_ += static_cast<char>(c);
    return true;
  }
  if (input.isKey(Key::Select)) {
    if (!matches()) return true;
    typed_.clear();
    rows_.resetSelection();
    app().startEmergencyMode();
    return true;
  }
  if (input.isKey(Key::Back)) {
    if (typed_.empty()) nav().back();
    else typed_.pop_back();
    return true;
  }
  return false;
}

bool EmergencyModeScreen::onInput(const Input& input, const Rect& area) {
  if (!on()) return formInput(input, area);
  if (input.isKey(Key::Back)) {
    nav().back();
    return true;
  }
  rebuild();
  bool chosen = false;
  const bool used = rows_.handle(input, below(area), &chosen);
  // Only a second press on the same row ends the mode: anything else takes the first one back.
  if (!(chosen && rows_.selected() == kEnd)) endArmed_ = false;
  if (chosen) choose(rows_.selected());
  return used;
}

void EmergencyModeScreen::choose(size_t row) {
  const AppCore::State::EmergencyModeState& mode = state().emergencyMode;
  switch (row) {
    case kRadio:
      // The radio of an SOS ends with "End SOS" (D-62): the row leads there.
      if (state().emergencyRadio) {
        if (app().beginSos()) nav().open(screen::kSos);
      } else if (mode.radio) app().switchRadioOff();
      else app().requestRadioStart();
      return;
    case kModem: app().setCellularEnabled(!state().cellularEnabled); return;
    case kSearch: app().setEmergencySearch(!mode.search); return;
    case kGps: app().setEmergencyGps(!mode.gps); return;
    case kEnd:
      if (!endArmed_) {
        endArmed_ = true;
        return;
      }
      endArmed_ = false;
      app().endEmergencyMode();
      nav().back();
      return;
  }
}

}  // namespace ui
