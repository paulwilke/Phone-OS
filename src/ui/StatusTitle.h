#pragma once

// What a page may put in the status bar in place of the network, the date and the battery: a title on the left
// and a short text on the right (the book being read and how far, D-83). A page that is read for a long time
// does not need the rest, and the child is not distracted by it. What must not be missed stays: the battery,
// when it is low on the battery alone (the frame keeps its five bars at the right edge); a call or a message
// takes the screen or the notice line as everywhere.

#include <string>

namespace ui {

struct StatusTitle {
  std::string left;    // shortened with an ellipsis when it does not fit
  std::string right;
  bool empty() const { return left.empty() && right.empty(); }
};

}  // namespace ui
