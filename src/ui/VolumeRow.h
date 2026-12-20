#pragma once

// The volume as a call shows it, for every page that has one (the call, the voice recorder's playback): a row of
// boxes, filled up to the level, and below it the two buttons "Quieter" and "Louder" that share the page's width.
// One drawing for both, so that the child finds the same thing in the same place (the owner, 2026-12-20: "the
// same volume control as in a call").

#include <string>

#include "ui/Display.h"

namespace ui {

struct VolumeButtons {
  Rect quieter, louder;
};

// Draws the boxes at `y` and the buttons under them, inside `area`; returns where the buttons were drawn, for
// the taps, and sets `y` below them.
VolumeButtons drawVolumeRow(Display& display, const Rect& area, int& y, int level, int maxLevel,
                            const std::string& quieter, const std::string& louder);

}  // namespace ui
