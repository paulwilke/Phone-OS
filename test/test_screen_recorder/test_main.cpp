// Host tests for the voice recorder's page in the device's frame (D-77): the list, a recording with its soft keys,
// a minute more by a press or a tap, Back that ends and keeps, leaving the page, the question before deleting,
// and every view inside the screen in every language.
// allow-non-english: the catalogs under test contain German and French.

#include <unity.h>

#include <DeviceRig.h>
#include <Shows.h>
#include <apps/recorder/Recorder.h>
#include <apps/recorder/RecorderView.h>
#include <fakes/FakeConfigStore.h>
#include <fakes/FakeSound.h>
#include <ui/screens/AppHostScreen.h>

using namespace people;
using namespace ui;
using Outcome = apps::Recorder::Outcome;
using State = apps::Recorder::State;

void setUp() {}
void tearDown() {}

namespace {

const Rect kContent = ScreenLayout::standard().content;

struct FakeServices : apps::Services {
  apps::Conditions c;
  apps::LocalTime time{true, 2026, 12, 17, 14, 30, 5};
  apps::Conditions conditions() override { return c; }
  apps::LocalTime now() override { return time; }
  void log(const std::string&) override {}
};

struct Page {
  DeviceRig rig;
  FakeConfigStore store;
  FakeSound sound;
  FakeServices services;
  apps::Folder folder{store, "/memos"};
  apps::Recorder recorder{sound, folder, services};
  apps::RecorderView view{recorder, rig.translator};
  AppHostScreen screen{rig.context(), view};
  uint32_t now = 1000;

  Page() {
    services.c.batteryMillivolts = 3900;
    recorder.poll(now);
    screen.onEnter();
    draw();
  }
  void draw() { screen.render(rig.frame); }
  void key(Key k) {
    screen.handle(Input::pressed(k));
    draw();
  }
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 100) {
      sound.tone(100);
      sound.play(1600);
      now += 100;
      recorder.poll(now);
    }
    draw();
  }
  bool says(const std::string& text) {
    for (FontSize size : {FontSize::Text, FontSize::Small, FontSize::Large})
      for (bool focused : {false, true})
        if (shows::text(rig.frame, text, size, kContent, focused)) return true;
    return false;
  }
  size_t memos() { return recorder.memos().size(); }
};

}  // namespace

void test_the_list_offers_a_minute_and_until_stopped() {
  Page page;
  TEST_ASSERT_TRUE(page.says("Voice recorder"));
  TEST_ASSERT_TRUE(page.says("Record a minute"));
  TEST_ASSERT_TRUE(page.says("Record nonstop"));
  TEST_ASSERT_EQUAL_STRING("Back", page.screen.softKeys().back.c_str());
  TEST_ASSERT_FALSE(page.screen.preventsAutoLock());
}

void test_a_minute_runs_with_stop_and_one_more_minute_on_the_keys_and_the_device_stays_awake() {
  Page page;
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.recorder.state() == State::Recording);
  TEST_ASSERT_TRUE(page.says("Recording"));
  TEST_ASSERT_TRUE(page.says("Each press adds a minute"));
  TEST_ASSERT_EQUAL_STRING("Stop", page.screen.softKeys().back.c_str());
  TEST_ASSERT_EQUAL_STRING("+1 min", page.screen.softKeys().action.c_str());
  TEST_ASSERT_TRUE(page.screen.preventsAutoLock());
}

void test_a_press_or_a_tap_adds_a_minute() {
  Page page;
  page.key(Key::Select);
  page.run(10000);
  const uint32_t left = page.recorder.secondsLeft(page.now);
  page.key(Key::Select);
  TEST_ASSERT_EQUAL_UINT32(left + 60, page.recorder.secondsLeft(page.now));
  page.screen.handle(Input::touch(kContent.x + kContent.w / 2, kContent.y + kContent.h / 2));
  TEST_ASSERT_EQUAL_UINT32(left + 120, page.recorder.secondsLeft(page.now));
}

void test_until_stopped_has_no_minute_key_and_back_ends_it_without_leaving_the_page() {
  Page page;
  page.key(Key::Down);
  page.key(Key::Select);
  TEST_ASSERT_TRUE(page.recorder.untilStopped());
  TEST_ASSERT_TRUE(page.screen.softKeys().action.empty());
  page.run(30000);
  TEST_ASSERT_TRUE(page.says("0:30 recorded"));
  page.key(Key::Back);
  TEST_ASSERT_TRUE(page.recorder.state() == State::Idle);
  TEST_ASSERT_TRUE(page.rig.nav.calls.empty());          // the page stays
  TEST_ASSERT_EQUAL(1, page.memos());
  TEST_ASSERT_TRUE(page.says("The recording is saved."));
}

void test_a_stray_key_while_recording_does_not_leave_the_page() {
  Page page;
  page.key(Key::Select);
  page.key(Key::Up);
  page.key(Key::Down);
  TEST_ASSERT_TRUE(page.recorder.state() == State::Recording);
  TEST_ASSERT_TRUE(page.rig.nav.calls.empty());
}

void test_leaving_the_page_ends_the_recording_and_keeps_it() {
  Page page;
  page.key(Key::Select);
  page.run(5000);
  page.screen.onLeave();
  TEST_ASSERT_TRUE(page.recorder.state() == State::Idle);
  TEST_ASSERT_EQUAL(1, page.memos());
}

void test_back_on_the_list_leaves_the_page() {
  Page page;
  page.key(Key::Back);
  TEST_ASSERT_EQUAL_STRING("back", page.rig.nav.last().c_str());
}

void test_deleting_asks_first_and_keep_is_where_the_selection_starts() {
  Page page;
  page.key(Key::Select);
  page.run(3000);
  page.key(Key::Back);
  TEST_ASSERT_EQUAL(1, page.memos());
  page.key(Key::Down);
  page.key(Key::Down);
  page.key(Key::Select);                 // the recording
  TEST_ASSERT_TRUE(page.says("Play"));
  page.key(Key::Down);
  page.key(Key::Select);                 // delete
  TEST_ASSERT_TRUE(page.says("Delete this recording?"));
  page.key(Key::Select);                 // a second press keeps it
  TEST_ASSERT_EQUAL(1, page.memos());
  page.key(Key::Down);
  page.key(Key::Select);
  page.key(Key::Up);
  page.key(Key::Select);                 // yes
  TEST_ASSERT_EQUAL(0, page.memos());
  TEST_ASSERT_TRUE(page.says("Voice recorder"));
}

void test_a_delete_the_card_refuses_is_said_on_the_list_where_the_recording_still_stands() {
  Page page;
  page.key(Key::Select);
  page.run(3000);
  page.key(Key::Back);
  page.key(Key::Down);
  page.key(Key::Down);
  page.key(Key::Select);                 // the recording
  page.key(Key::Down);
  page.key(Key::Select);                 // delete
  page.key(Key::Up);
  page.store.failRemoves(true);
  page.key(Key::Select);                 // yes, but the card refuses
  TEST_ASSERT_EQUAL(1, page.memos());
  TEST_ASSERT_EQUAL((int)apps::Recorder::Outcome::NotDeleted, (int)page.recorder.outcome());
  TEST_ASSERT_TRUE(page.says("Voice recorder"));
  // The line wraps on the narrow screen: its two halves.
  TEST_ASSERT_TRUE(page.says("The recording could not be"));
  TEST_ASSERT_TRUE(page.says("Please try again."));
  page.store.failRemoves(false);
  page.key(Key::Down);
  page.key(Key::Down);
  page.key(Key::Select);                 // the same recording again
  page.key(Key::Back);                   // and back to the list: opening it put the line away
  TEST_ASSERT_TRUE(page.says("Voice recorder"));
  TEST_ASSERT_FALSE(page.says("Please try again."));
  page.key(Key::Down);
  page.key(Key::Down);
  page.key(Key::Select);
  page.key(Key::Down);
  page.key(Key::Select);
  page.key(Key::Up);
  page.key(Key::Select);                 // yes, and now it goes
  TEST_ASSERT_EQUAL(0, page.memos());
}

void test_a_playback_has_the_volume_of_a_call_with_buttons_and_the_arrow_keys() {
  Page page;
  page.key(Key::Select);
  page.run(3000);
  page.key(Key::Back);
  page.key(Key::Down);
  page.key(Key::Down);
  page.key(Key::Select);                 // the recording
  page.key(Key::Select);                 // play
  TEST_ASSERT_TRUE(page.says("Playing"));
  TEST_ASSERT_TRUE(page.says("Volume"));
  TEST_ASSERT_TRUE(page.says("Quieter"));
  TEST_ASSERT_TRUE(page.says("Louder"));
  TEST_ASSERT_EQUAL(6, page.recorder.volume());
  page.key(Key::Up);
  TEST_ASSERT_EQUAL(7, page.recorder.volume());
  TEST_ASSERT_EQUAL(16, page.sound.gain());
  page.key(Key::Down);
  page.key(Key::Down);
  TEST_ASSERT_EQUAL(5, page.recorder.volume());
  const std::vector<Rect> buttons = page.view.targets(kContent);
  TEST_ASSERT_EQUAL(2, buttons.size());
  page.screen.handle(Input::touch(buttons[0].x + buttons[0].w / 2, buttons[0].y + buttons[0].h / 2));   // Quieter
  TEST_ASSERT_EQUAL(4, page.recorder.volume());
  page.screen.handle(Input::touch(buttons[1].x + buttons[1].w / 2, buttons[1].y + buttons[1].h / 2));   // Louder
  page.screen.handle(Input::touch(buttons[1].x + buttons[1].w / 2, buttons[1].y + buttons[1].h / 2));
  TEST_ASSERT_EQUAL(6, page.recorder.volume());
  TEST_ASSERT_EQUAL(apps::Recorder::State::Playing, page.recorder.state());   // the keys did not stop it
}

void test_every_view_is_drawn_inside_the_screen_in_every_language() {
  languages::forEach([](const std::string& language, i18n::Translator&) {
    // 0 the list after a refusal with the longest line, 1 a minute, 2 until stopped, 3 a playback,
    // 4 the recording's page, 5 the question, 6 the list after a delete the card refused.
    for (int view = 0; view < 7; ++view) {
      Page page;
      page.rig.language(language);
      if (view == 0) {
        page.services.c.schoolTime = true;
        page.key(Key::Select);
      } else {
        page.key(Key::Down);
        page.key(Key::Up);
        if (view == 2) page.key(Key::Down);
        page.key(Key::Select);
        page.run(view == 2 ? 65000 : 20000);   // a minute is still running in view 1, and stopped by Back from 3 on
        if (view >= 3) {
          page.key(Key::Back);
          page.key(Key::Down);
          page.key(Key::Down);
          page.key(Key::Select);
          if (view == 3) page.key(Key::Select);
          if (view >= 5) {
            page.key(Key::Down);
            page.key(Key::Select);
          }
          if (view == 6) {
            page.key(Key::Up);
            page.store.failRemoves(true);
            page.key(Key::Select);
          }
        }
      }
      FrameBuffer fb;
      page.screen.render(fb);
      bool outside = false;
      for (const auto& e : fb.clipEvents())
        if (language != "qps-ploc" || e.firstY < ScreenLayout::standard().softKeys.y) outside = true;
      TEST_ASSERT_FALSE_MESSAGE(outside, (language + " view " + std::to_string(view) + ":\n" + fb.describeClips()).c_str());
    }
  });
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_list_offers_a_minute_and_until_stopped);
  RUN_TEST(test_a_minute_runs_with_stop_and_one_more_minute_on_the_keys_and_the_device_stays_awake);
  RUN_TEST(test_a_press_or_a_tap_adds_a_minute);
  RUN_TEST(test_until_stopped_has_no_minute_key_and_back_ends_it_without_leaving_the_page);
  RUN_TEST(test_a_stray_key_while_recording_does_not_leave_the_page);
  RUN_TEST(test_leaving_the_page_ends_the_recording_and_keeps_it);
  RUN_TEST(test_back_on_the_list_leaves_the_page);
  RUN_TEST(test_deleting_asks_first_and_keep_is_where_the_selection_starts);
  RUN_TEST(test_a_delete_the_card_refuses_is_said_on_the_list_where_the_recording_still_stands);
  RUN_TEST(test_a_playback_has_the_volume_of_a_call_with_buttons_and_the_arrow_keys);
  RUN_TEST(test_every_view_is_drawn_inside_the_screen_in_every_language);
  return UNITY_END();
}
