#include "apps/recorder/RecorderView.h"

#include <cstdio>
#include <string_view>

#include "ui/Fonts.h"
#include "ui/PageTitle.h"
#include "ui/Text.h"

namespace apps {

namespace {
constexpr int kInset = 4;
constexpr uint32_t kStepSeconds = 10;

using Outcome = Recorder::Outcome;
using State = Recorder::State;

std::string twoDigits(int v) {
  char s[4];
  std::snprintf(s, sizeof s, "%02d", v % 100);
  return s;
}
}  // namespace

std::string RecorderView::clock(uint32_t seconds, bool steps) {
  if (steps) seconds -= seconds % kStepSeconds;
  return std::to_string(seconds / 60) + ":" + twoDigits((int)(seconds % 60));
}

std::string RecorderView::label(const Recorder::Memo& memo) {
  if (!memo.when.known) return memo.name.substr(0, memo.name.size() - 4);
  return t_.get("status.date-short", {{"month", memo.when.month}, {"day", memo.when.day}}) + " " + twoDigits(memo.when.hour) +
         ":" + twoDigits(memo.when.minute);
}

void RecorderView::enter() {
  page_ = Page::List;
  list_.resetSelection();
}

// Leaving the page ends what runs: nothing records in the background.
void RecorderView::leave() {
  if (recorder_.state() == State::Recording) recorder_.stop(Outcome::Left);
  else if (recorder_.state() == State::Playing) recorder_.stop(Outcome::Stopped);
  page_ = Page::List;
}

void RecorderView::rebuild() {
  std::vector<ui::ListItem> items;
  switch (page_) {
    case Page::List:
      memos_ = recorder_.memos();
      items.push_back({t_.get("recorder.record-minute"), false});
      items.push_back({t_.get("recorder.record-until-stopped"), false});
      for (const Recorder::Memo& m : memos_) items.push_back({label(m) + "  " + clock(m.seconds, false), true});
      break;
    case Page::Memo:
      items.push_back({t_.get("recorder.play"), false});
      items.push_back({t_.get("recorder.delete"), false});
      break;
    case Page::Confirm:
      items.push_back({t_.get("recorder.delete-yes"), false});
      items.push_back({t_.get("recorder.keep"), false});
      break;
  }
  const size_t selected = list_.selected();
  list_.setItems(std::move(items));
  list_.select(selected);
}

std::string RecorderView::outcomeText() {
  switch (recorder_.outcome()) {
    case Outcome::Saved: case Outcome::Left: return t_.get("recorder.saved");
    case Outcome::Call: return t_.get("recorder.outcome.call");
    case Outcome::SchoolTime: return t_.get("recorder.outcome.school-time");
    case Outcome::LowBattery: return t_.get("recorder.outcome.low-battery");
    case Outcome::CardFull: return t_.get("recorder.outcome.card-full");
    case Outcome::TooMany: return t_.get("recorder.outcome.too-many", {{"count", Recorder::kMaxFiles}});
    case Outcome::CardError: return t_.get("recorder.outcome.card-error");
    case Outcome::NoSound: return t_.get("recorder.outcome.no-sound");
    case Outcome::LongestReached: return t_.get("recorder.outcome.longest");
    case Outcome::BadFile: return t_.get("recorder.outcome.bad-file");
    case Outcome::NotDeleted: return t_.get("recorder.outcome.not-deleted");
    case Outcome::None: case Outcome::Played: case Outcome::Stopped: break;
  }
  return std::string();
}

// The title and, on the list, the line that says how the last recording ended; the list takes the rest.
ui::Rect RecorderView::listArea(const ui::Rect& area) {
  std::string title;
  std::string line;
  if (page_ == Page::List) {
    title = t_.get("recorder.title");
    line = outcomeText();
  } else if (page_ == Page::Memo) {
    title = label(memo_) + "  " + clock(memo_.seconds, false);
  } else {
    title = t_.get("recorder.delete-question");
  }
  int top = ui::pageTitleHeight(area, title);
  if (!line.empty()) top += (int)ui::text::wrap(ui::font(ui::FontSize::Small), line, area.w - 2 * kInset).size() * ui::font(ui::FontSize::Small).lineHeight() + 2;
  return {area.x, area.y + top, area.w, area.h - top};
}

void RecorderView::draw(ui::Display& display, const ui::Rect& area) {
  if (recorder_.state() != State::Idle) return drawRunning(display, area);
  rebuild();
  std::string title = page_ == Page::List ? t_.get("recorder.title")
                      : page_ == Page::Memo ? label(memo_) + "  " + clock(memo_.seconds, false)
                                            : t_.get("recorder.delete-question");
  int y = area.y + ui::drawPageTitle(display, area, title);
  if (page_ == Page::List) {
    const std::string line = outcomeText();   // the lines below are views into it
    const ui::Font& small = ui::font(ui::FontSize::Small);
    for (std::string_view part : ui::text::wrap(small, line, area.w - 2 * kInset)) {
      ui::text::draw(display, small, area.x + kInset, y, part);
      y += small.lineHeight();
    }
  }
  list_.draw(display, listArea(area));
}

void RecorderView::drawRunning(ui::Display& display, const ui::Rect& area) {
  const bool recording = recorder_.state() == State::Recording;
  const ui::Font& large = ui::font(ui::FontSize::Large);
  const ui::Font& text = ui::font(ui::FontSize::Text);
  const ui::Font& small = ui::font(ui::FontSize::Small);
  int y = area.y + area.h / 4;
  // Wrapped: a longer word of another language must not leave the screen.
  const std::string what = t_.get(recording ? "recorder.recording" : "recorder.playing");
  for (std::string_view part : ui::text::wrap(large, what, area.w - 2 * kInset)) {
    ui::text::drawCentered(display, large, area, y, part);
    y += large.lineHeight();
  }
  y += 8;
  std::string time;
  if (!recording) time = clock(recorder_.seconds()) + " / " + clock(recorder_.playSeconds(), false);
  else if (recorder_.untilStopped()) time = t_.get("recorder.recorded", {{"time", clock(recorder_.seconds()).c_str()}});
  else time = t_.get("recorder.ends-in", {{"time", clock(recorder_.secondsLeft(recorder_.lastPollMs()) + kStepSeconds - 1).c_str()}});
  // Wrapped: "{time} recorded" is short in every language, but a longer one must not leave the screen.
  for (std::string_view part : ui::text::wrap(text, time, area.w - 2 * kInset)) {
    ui::text::drawCentered(display, text, area, y, part);
    y += text.lineHeight();
  }
  y += 12;
  volume_ = ui::VolumeButtons{};
  if (!recording) {
    // The same as in a call (ui/VolumeRow.h), with the call's words: the child knows them from there.
    const std::string volume = t_.get("call.volume");   // wrap() gives views into it: it must outlive the loop
    for (std::string_view part : ui::text::wrap(text, volume, area.w - 2 * kInset)) {
      ui::text::drawCentered(display, text, area, y, part);
      y += text.lineHeight();
    }
    y += 8;
    volume_ = ui::drawVolumeRow(display, area, y, recorder_.volume(), Recorder::kMaxVolume, t_.get("call.quieter"),
                                t_.get("call.louder"));
  }
  if (recording && !recorder_.untilStopped()) {
    const std::string hint = t_.get("recorder.more-hint");
    for (std::string_view part : ui::text::wrap(small, hint, area.w - 2 * kInset)) {
      ui::text::drawCentered(display, small, area, y, part);
      y += small.lineHeight();
    }
  }
}

ui::SoftKeys RecorderView::keys() {
  ui::SoftKeys keys;
  if (recorder_.state() != State::Idle) {
    keys.back = t_.get("recorder.stop");
    if (recorder_.state() == State::Recording && !recorder_.untilStopped()) keys.action = t_.get("recorder.more");
    return keys;
  }
  rebuild();
  keys.back = t_.get("key.back");
  keys.action = t_.get("key.choose");
  keys.scroll = list_.count() > 1;
  return keys;
}

std::vector<ui::Rect> RecorderView::targets(const ui::Rect& area) {
  if (recorder_.state() == State::Recording && !recorder_.untilStopped()) return {area};   // a tap anywhere: a minute more
  if (recorder_.state() == State::Playing) return {volume_.quieter, volume_.louder};
  if (recorder_.state() != State::Idle) return {};
  rebuild();
  return list_.targets(listArea(area));
}

void RecorderView::choose(size_t row) {
  switch (page_) {
    case Page::List:
      if (row < 2) {
        recorder_.record(row == 1, recorder_.lastPollMs());
      } else if (row - 2 < memos_.size()) {
        memo_ = memos_[row - 2];
        page_ = Page::Memo;
        list_.resetSelection();
        recorder_.clearOutcome();
      }
      return;
    case Page::Memo:
      if (row == 0) recorder_.play(memo_.name, recorder_.lastPollMs());
      else {
        page_ = Page::Confirm;
        list_.select(1);   // "keep" is where the selection starts: a second press does not delete by mistake
      }
      return;
    case Page::Confirm:
      if (row == 0) {
        recorder_.remove(memo_.name);   // a refusal is said on the list, where the recording still stands
        page_ = Page::List;
        list_.resetSelection();
      } else {
        page_ = Page::Memo;
        list_.resetSelection();
      }
      return;
  }
}

bool RecorderView::input(const ui::Input& input, const ui::Rect& area) {
  if (recorder_.state() == State::Recording) {
    if (input.isKey(ui::Key::Back)) recorder_.stop(Outcome::Saved);
    else if (input.isKey(ui::Key::Select) || input.kind == ui::Input::Kind::Touch) recorder_.extend();
    return true;   // nothing else while it records: a stray key must not leave the page and end it
  }
  if (recorder_.state() == State::Playing) {
    if (input.isKey(ui::Key::Back)) recorder_.stop(Outcome::Stopped);
    else if (input.isKey(ui::Key::Up)) recorder_.changeVolume(+1);
    else if (input.isKey(ui::Key::Down)) recorder_.changeVolume(-1);
    else if (input.kind == ui::Input::Kind::Touch && volume_.quieter.contains(input.x, input.y)) recorder_.changeVolume(-1);
    else if (input.kind == ui::Input::Kind::Touch && volume_.louder.contains(input.x, input.y)) recorder_.changeVolume(+1);
    return true;
  }
  if (input.isKey(ui::Key::Back)) {
    if (page_ == Page::List) return false;   // the frame leaves the page
    page_ = page_ == Page::Confirm ? Page::Memo : Page::List;
    list_.resetSelection();
    return true;
  }
  rebuild();
  bool chosen = false;
  const bool used = list_.handle(input, listArea(area), &chosen);
  if (chosen) choose(list_.selected());
  return used || chosen;
}

}  // namespace apps
