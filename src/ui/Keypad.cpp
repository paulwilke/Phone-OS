#include "ui/Keypad.h"

#include "ui/Fonts.h"
#include "ui/Shapes.h"
#include "ui/Text.h"

namespace ui {
namespace keypad {

namespace {
constexpr int kGap = 4;
}  // namespace

std::vector<Rect> rects(const Rect& area, int top) {
  const int cellWidth = (area.w - kGap * (static_cast<int>(kColumns) + 1)) / static_cast<int>(kColumns);
  const int cellHeight = (area.bottom() - top - kGap * (static_cast<int>(kRows) + 1)) / static_cast<int>(kRows);
  std::vector<Rect> out;
  for (size_t i = 0; i < kKeys; ++i) {
    const int col = static_cast<int>(i % kColumns), row = static_cast<int>(i / kColumns);
    out.push_back({area.x + kGap + col * (cellWidth + kGap), top + kGap + row * (cellHeight + kGap), cellWidth, cellHeight});
  }
  return out;
}

void draw(Display& display, const std::vector<Rect>& rects, const char* const (&labels)[kKeys]) {
  const Font& big = font(FontSize::Tile);
  for (size_t i = 0; i < rects.size() && i < kKeys; ++i) {
    const Rect& key = rects[i];
    if (key.h < 8) break;
    if (!*labels[i]) continue;
    shapes::outlineRoundRect(display, key, 8);
    display.fillRect({key.x + 9, key.bottom(), key.w - 17, 1}, true);   // the shadow that makes a button a button
    display.fillRect({key.right(), key.y + 9, 1, key.h - 17}, true);
    text::drawCentered(display, big, key, key.y + (key.h - big.lineHeight()) / 2, labels[i]);
  }
}

}  // namespace keypad
}  // namespace ui
