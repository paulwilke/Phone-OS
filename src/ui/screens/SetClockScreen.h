#pragma once

// Date and time typed in by hand (D-92): for the device that has neither a mobile network nor a view of the sky,
// so that nobody tells it the time. The clock page and the radio page lead here, and only when the core allows it
// (`AppCore::clockMaySet`): not in the first minutes, in which the time usually comes by itself, and never once a
// network or the satellites have told it.
//
// Ten digits in one fixed order, day.month.year hour:minute, on the keys of the number page or the keyboard; the
// line above the field asks for the part that comes next. Under the field stands what a wrong time does, and
// when all is typed the date in words, so that a month taken for a day is seen before it is set.
//
//   Set ↵    sets the clock and goes back; a date that does not exist is said and stays
//   Back ⌫   deletes the last digit; with an empty field it goes back

#include <string>
#include <vector>

#include "ui/AppScreen.h"

namespace ui {

class SetClockScreen : public AppScreen {
public:
  using AppScreen::AppScreen;

  static constexpr size_t kDigits = 10;  // DDMMYYhhmm; the century is 20

  // Opened afresh each time.
  void onEnter() override { digits_.clear(); }

protected:
  void draw(Display& display, const Rect& area) override;
  SoftKeys keys() override;
  bool onInput(const Input& input, const Rect& area) override;
  std::vector<Rect> targets(const Rect& area) override;

private:
  bool complete() const { return digits_.size() == kDigits; }
  int number(size_t at) const;   // the two digits from `at`
  // The typed time; not known while digits are missing or when there is no such date or time.
  AppCore::State::WallClock typed() const;
  std::string field() const;
  void append(char c);
  void deleteLast();
  std::vector<Rect> keyRects(const Rect& area) const;
  Rect fieldRect(const Rect& area) const;

  std::string digits_;
};

}  // namespace ui
