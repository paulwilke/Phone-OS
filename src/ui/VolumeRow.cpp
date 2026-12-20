#include "ui/VolumeRow.h"

#include "ui/SoftKeys.h"
#include "ui/Symbols.h"

namespace ui {

namespace {
constexpr int kBoxWidth = 22, kBoxGap = 6, kBoxHeight = 18;
constexpr int kButtonHeight = 32;   // as tall as the soft keys: a finger finds them the same way
}  // namespace

VolumeButtons drawVolumeRow(Display& display, const Rect& area, int& y, int level, int maxLevel,
                            const std::string& quieter, const std::string& louder) {
  const int total = maxLevel * kBoxWidth + (maxLevel - 1) * kBoxGap;
  int x = area.x + (area.w - total) / 2;
  for (int i = 0; i < maxLevel; ++i) {
    const Rect box{x, y, kBoxWidth, kBoxHeight};
    if (i < level) display.fillRect(box, true);
    else display.outlineRect(box, true);
    x += kBoxWidth + kBoxGap;
  }
  y += kBoxHeight + 10;
  // The two buttons share the width of the page, wider than the row of boxes: a finger, and "Moins fort".
  const int left = area.x + 8, width = area.w - 16;
  const int half = (width - kBoxGap) / 2;
  VolumeButtons buttons{{left, y, half, kButtonHeight}, {left + width - half, y, half, kButtonHeight}};
  drawSoftKeyButton(display, buttons.quieter, quieter, symbol::kDown, true);
  drawSoftKeyButton(display, buttons.louder, louder, symbol::kUp, false);
  y += kButtonHeight;
  return buttons;
}

}  // namespace ui
