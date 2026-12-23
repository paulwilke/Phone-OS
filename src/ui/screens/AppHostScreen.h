#pragma once

// The frame for the page of an app built into the firmware (D-77): the status bar, the notice line and the soft
// keys are the device's, the content is the app's (apps::View). The app gets the keys, the taps on its content
// and when it is shown or left; it does not get the core. A Back the app does not use goes back.

#include "apps/AppView.h"
#include "ui/AppScreen.h"

namespace ui {

class AppHostScreen : public AppScreen {
public:
  AppHostScreen(ScreenContext context, apps::View& view) : AppScreen(context), view_(view) {}

  void onEnter() override { view_.enter(); }
  void onLeave() override { view_.leave(); }
  bool preventsAutoLock() const override { return view_.keepsAwake(); }
  bool wantsShift() const override { return view_.wantsShift(); }

protected:
  void draw(Display& display, const Rect& area) override { view_.draw(display, area); }
  SoftKeys keys() override { return view_.keys(); }
  StatusTitle statusTitle() override { return view_.statusTitle(); }
  bool onInput(const Input& input, const Rect& area) override {
    if (view_.input(input, area)) return true;
    if (!input.isKey(Key::Back)) return false;
    nav().back();
    return true;
  }
  std::vector<Rect> targets(const Rect& area) override { return view_.targets(area); }

private:
  apps::View& view_;
};

}  // namespace ui
