#pragma once

// The voice recorder's page (D-77).
//
//   the list     "Record a minute", "Record nonstop", then the recordings, the newest first
//   a recording  big: "Recording", the time left (or recorded) in steps of 10 seconds; Select or a tap adds a
//                minute; Back stops and saves
//   a playback   the recording's time and how far it got, and the volume as a call has it: seven boxes,
//                "Quieter" and "Louder" under them, the keys Up and Down too; Back stops
//   a recording  chosen in the list: "Play", "Delete" (with a question)
//
// The time moves in steps of 10 seconds, not every second: each change of the picture keeps the e-ink panel busy
// for about half a second and every tenth flashes the whole panel.
//
// Leaving the page ends what runs: a recording is saved. So it never runs in the background or in a pocket with
// the screen locked (the owner, 2026-12-17). While it runs the device does not lock by itself.

#include <string>
#include <vector>

#include "apps/AppView.h"
#include "apps/recorder/Recorder.h"
#include "i18n/Translator.h"
#include "ui/ListView.h"
#include "ui/VolumeRow.h"

namespace apps {

class RecorderView : public View {
public:
  RecorderView(Recorder& recorder, i18n::Translator& translator) : recorder_(recorder), t_(translator) {}

  void enter() override;
  void leave() override;
  void draw(ui::Display& display, const ui::Rect& area) override;
  ui::SoftKeys keys() override;
  bool input(const ui::Input& input, const ui::Rect& area) override;
  std::vector<ui::Rect> targets(const ui::Rect& area) override;
  bool keepsAwake() const override { return recorder_.state() != Recorder::State::Idle; }

  // "17.12. 14:30" in the language's order, or the name for a recording made without a clock.
  std::string label(const Recorder::Memo& memo);
  // m:ss, rounded down to the step of 10 seconds the page shows.
  static std::string clock(uint32_t seconds, bool steps = true);

private:
  enum class Page : uint8_t { List, Memo, Confirm };

  void rebuild();
  ui::Rect listArea(const ui::Rect& area);
  void drawRunning(ui::Display& display, const ui::Rect& area);
  std::string outcomeText();
  void choose(size_t row);

  Recorder& recorder_;
  i18n::Translator& t_;
  Page page_ = Page::List;
  ui::ListView list_;
  std::vector<Recorder::Memo> memos_;
  Recorder::Memo memo_;   // the one chosen
  ui::VolumeButtons volume_;   // where the playback's buttons were drawn last; a tap is matched against them
};

}  // namespace apps
