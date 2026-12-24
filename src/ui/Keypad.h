#pragma once

// Twelve large keys in three columns, as on every phone: the number page and the page that sets the clock type
// with them. The page says what stands on the keys; a key without a word is not drawn.

#include <cstddef>
#include <vector>

#include "ui/Display.h"

namespace ui {
namespace keypad {

constexpr size_t kColumns = 3;
constexpr size_t kRows = 4;
constexpr size_t kKeys = kColumns * kRows;

// Where the keys are, in reading order, from `top` to the end of the page: for drawing and for touch.
std::vector<Rect> rects(const Rect& area, int top);
void draw(Display& display, const std::vector<Rect>& rects, const char* const (&labels)[kKeys]);

}  // namespace keypad
}  // namespace ui
