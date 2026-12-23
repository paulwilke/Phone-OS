#pragma once

// The page of an app built into the firmware (D-77), as the frame of the device shows it.
//
// The frame (status bar, notice line, soft keys) is the device's: ui::AppHostScreen draws it and gives the app
// the rectangle in between, the keys and the taps on its content. The app does not get `AppCore`, so its page
// cannot dial or send; it draws with the plain parts of src/ui/ (a list, text, shapes) and reads its words from
// the catalogs. A Back the page does not use leaves the page.

#include <vector>

#include "ui/Display.h"
#include "ui/Input.h"
#include "ui/SoftKeys.h"
#include "ui/StatusTitle.h"

namespace apps {

class View {
public:
  virtual ~View() = default;

  // The page became the visible one, or stopped being it, for whatever reason (ui::Screen::onEnter/onLeave):
  // a call that takes the screen, the lock, the home key. An app that runs because it is seen stops in leave().
  virtual void enter() {}
  virtual void leave() {}

  virtual void draw(ui::Display& display, const ui::Rect& area) = 0;
  virtual ui::SoftKeys keys() = 0;
  // A key, or a tap on the content. False when it was not used.
  virtual bool input(const ui::Input& input, const ui::Rect& area) = 0;
  // Where a tap on the content does something, as last drawn in `area`.
  virtual std::vector<ui::Rect> targets(const ui::Rect& area) {
    (void)area;
    return {};
  }
  // What the status bar says instead of the network, the date and the battery while the page shows it; empty: the
  // device's bar (ui/StatusTitle.h).
  virtual ui::StatusTitle statusTitle() { return {}; }
  // The device must not lock by itself while this is true.
  virtual bool keepsAwake() const { return false; }
  // Whether the view uses a Shift key tapped alone (ui::Screen::wantsShift).
  virtual bool wantsShift() const { return false; }
};

}  // namespace apps
