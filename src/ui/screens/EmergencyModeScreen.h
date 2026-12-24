#pragma once

// The emergency mode's page (D-96), reached by the last tile of the home screen, on every device.
//
//   off   says what the mode does and shows a word (`emergency-mode.word`, one of plain letters in every language);
//         whoever types it on the keyboard and presses "Switch on" has understood what they do. Upper and lower case
//         are the same. A word that cannot be typed (in a catalog on the card) is replaced by "emergency". Back
//         deletes, and goes back from an empty field.
//   on    the switches of the mode, one row each: the radio, the mobile network, the automatic search for it, GPS;
//         and the row that ends the mode, which asks for a second press.
//
// The page shows what the core says (AppCore::State::emergencyMode) and decides nothing.

#include <string>
#include <vector>

#include "ui/AppScreen.h"
#include "ui/OptionRows.h"

namespace ui {

class EmergencyModeScreen : public AppScreen {
public:
  using AppScreen::AppScreen;

  static constexpr size_t kMaxLetters = 16;

  void onEnter() override {
    typed_.clear();
    endArmed_ = false;
    rows_.resetSelection();
  }

  const std::string& typed() const { return typed_; }

protected:
  void draw(Display& display, const Rect& area) override;
  SoftKeys keys() override;
  bool onInput(const Input& input, const Rect& area) override;
  std::vector<Rect> targets(const Rect& area) override;

private:
  enum Row : size_t { kRadio, kModem, kSearch, kGps, kEnd };

  bool on() const { return state().emergencyMode.on; }
  std::string title();
  std::string word();
  bool matches();
  void drawForm(Display& display, const Rect& area);
  bool formInput(const Input& input, const Rect& area);
  void rebuild();
  void choose(size_t row);
  Rect below(const Rect& area);

  std::string typed_;
  bool endArmed_ = false;
  OptionRows rows_;
};

}  // namespace ui
