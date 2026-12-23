#pragma once

// The fonts of the interface, and the book reader's two extra reading sizes. Sizes are named by their role; the pixel sizes are in
// docs/ui/ui-text.md.

#include "ui/Font.h"

namespace ui {

enum class FontSize {
  Small,  // bold: status bar, soft keys
  Text,   // lists, messages
  Tile,   // bold: tiles of the home screen
  Large,  // bold: clock, caller's name
  // The book reader (D-83): running text in a smaller and a larger regular face than Text. Letters and
  // punctuation only, no interface symbols.
  BookSmall,
  BookLarge,
};

const Font& font(FontSize size);

}  // namespace ui
