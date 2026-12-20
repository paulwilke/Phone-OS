// The voice recorder's logic (D-77): a minute and a minute more per press, or until stopped in files of ten
// minutes; the phone's rules end it and keep what was recorded; the files are plain WAV; a playback gives way.

#include <unity.h>

#include <string>
#include <vector>

#include <apps/recorder/Recorder.h>
#include <apps/recorder/Wav.h>
#include <fakes/FakeConfigStore.h>
#include <fakes/FakeSound.h>

using namespace apps;
using Outcome = Recorder::Outcome;

void setUp() {}
void tearDown() {}

namespace {
struct FakeServices : Services {
  Conditions c;
  LocalTime time;
  std::vector<std::string> lines;
  Conditions conditions() override { return c; }
  LocalTime now() override { return time; }
  void log(const std::string& line) override { lines.push_back(line); }
  bool logged(const std::string& part) const {
    for (const std::string& l : lines)
      if (l.find(part) != std::string::npos) return true;
    return false;
  }
};

struct Rig {
  FakeConfigStore store;
  FakeSound sound;
  FakeServices services;
  Folder folder{store, "/memos"};
  Recorder recorder{sound, folder, services};
  uint32_t now = 0;
  Rig() {
    services.time = {true, 2026, 12, 17, 14, 30, 5};
    services.c.batteryMillivolts = 3900;
  }
  // `ms` of sound, a pass of the loop every 100 ms.
  void run(uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 100) {
      sound.tone(100);
      now += 100;
      recorder.poll(now);
    }
  }
  std::string file(const std::string& name) {
    std::string data;
    store.read("/memos/" + name, data, 1u << 30);
    return data;
  }
  uint32_t headerData(const std::string& name) {
    uint32_t data = 0;
    TEST_ASSERT_TRUE_MESSAGE(wav::readable(file(name), data), name.c_str());
    return data;
  }
};

int16_t sampleAt(const std::string& wavFile, size_t index) {
  const size_t at = wav::kHeaderBytes + 2 * index;
  return (int16_t)((uint8_t)wavFile[at] | ((uint8_t)wavFile[at + 1] << 8));
}
}  // namespace

void test_a_recording_takes_a_minute_and_is_a_complete_wav_file() {
  Rig rig;
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.record(false, rig.now));
  TEST_ASSERT_TRUE(rig.sound.recording());
  TEST_ASSERT_EQUAL(16000, rig.sound.rate());
  TEST_ASSERT_TRUE(rig.recorder.needsCpu());
  rig.run(30000);
  TEST_ASSERT_EQUAL(30, rig.recorder.secondsLeft(rig.now));
  rig.run(30000);
  TEST_ASSERT_EQUAL(Recorder::State::Idle, rig.recorder.state());
  TEST_ASSERT_EQUAL(Outcome::Saved, rig.recorder.outcome());
  TEST_ASSERT_FALSE(rig.sound.running());
  TEST_ASSERT_FALSE(rig.recorder.needsCpu());
  const std::string name = "20261217-143005.wav";
  TEST_ASSERT_EQUAL(60 * 32000, rig.headerData(name));
  TEST_ASSERT_EQUAL(44 + 60 * 32000, rig.file(name).size());
  TEST_ASSERT_EQUAL(36 + 60 * 32000, wav::get32(rig.file(name), 4));
  TEST_ASSERT_EQUAL(1, sampleAt(rig.file(name), 1));   // the samples in their order, nothing lost at the start
  TEST_ASSERT_EQUAL(959999 & 0x7FFF, sampleAt(rig.file(name), 959999) & 0x7FFF);
}

void test_the_card_is_written_in_pieces_not_at_every_pass() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  TEST_ASSERT_TRUE(rig.store.appends() < 130);   // 1.9 MB in pieces of 16 KB, and the header
  TEST_ASSERT_TRUE(rig.store.appends() > 100);
}

void test_each_press_adds_a_minute() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(30000);
  rig.recorder.extend();
  TEST_ASSERT_EQUAL(90, rig.recorder.secondsLeft(rig.now));
  rig.run(60000);
  TEST_ASSERT_EQUAL(Recorder::State::Recording, rig.recorder.state());
  rig.run(30000);
  TEST_ASSERT_EQUAL(Outcome::Saved, rig.recorder.outcome());
  TEST_ASSERT_EQUAL(120 * 32000, rig.headerData("20261217-143005.wav"));
}

void test_a_recording_until_stopped_runs_past_the_minute_until_stopped() {
  Rig rig;
  rig.recorder.record(true, rig.now);
  rig.run(90000);
  TEST_ASSERT_EQUAL(Recorder::State::Recording, rig.recorder.state());
  TEST_ASSERT_EQUAL(0, rig.recorder.secondsLeft(rig.now));
  TEST_ASSERT_EQUAL(90, rig.recorder.seconds());
  rig.recorder.stop(Outcome::Saved);
  TEST_ASSERT_EQUAL(90 * 32000, rig.headerData("20261217-143005.wav"));
}

void test_a_long_recording_goes_to_files_of_ten_minutes_without_a_gap() {
  Rig rig;
  rig.recorder.record(true, rig.now);
  rig.run(9 * 60000);
  rig.services.time.minute = 40;   // the clock went on: the second file is named when it begins
  rig.run(6 * 60000);
  rig.recorder.stop(Outcome::Saved);
  const std::string first = rig.file("20261217-143005.wav");
  const std::string second = rig.file("20261217-144005.wav");
  TEST_ASSERT_EQUAL(600 * 32000, rig.headerData("20261217-143005.wav"));
  TEST_ASSERT_EQUAL(300 * 32000, rig.headerData("20261217-144005.wav"));
  const int16_t last = sampleAt(first, 600 * 16000 - 1);
  TEST_ASSERT_EQUAL((last + 1) & 0x7FFF, sampleAt(second, 0));  // not a sample lost or doubled between them
  TEST_ASSERT_EQUAL(900, rig.recorder.seconds());
}

void test_a_recording_until_stopped_ends_at_the_parents_longest() {
  Rig rig;
  rig.recorder.setLongestMinutes(2);
  rig.recorder.record(true, rig.now);
  rig.run(3 * 60000);
  TEST_ASSERT_EQUAL(Outcome::LongestReached, rig.recorder.outcome());
  TEST_ASSERT_EQUAL(Recorder::State::Idle, rig.recorder.state());
}

void test_a_call_ends_a_recording_and_keeps_what_was_recorded() {
  Rig rig;
  rig.recorder.record(true, rig.now);
  rig.run(10000);
  rig.services.c.callActive = true;
  rig.run(100);
  TEST_ASSERT_EQUAL(Outcome::Call, rig.recorder.outcome());
  TEST_ASSERT_FALSE(rig.sound.running());
  TEST_ASSERT_TRUE(rig.headerData("20261217-143005.wav") >= 10 * 32000);
}

void test_nothing_starts_during_a_call_or_school_time() {
  Rig rig;
  rig.services.c.callActive = true;
  TEST_ASSERT_EQUAL(Outcome::Call, rig.recorder.record(false, rig.now));
  rig.services.c.callActive = false;
  rig.services.c.schoolTime = true;
  TEST_ASSERT_EQUAL(Outcome::SchoolTime, rig.recorder.record(false, rig.now));
  TEST_ASSERT_EQUAL(0, rig.sound.starts());
  TEST_ASSERT_EQUAL(0, rig.folder.list().size());
}

void test_school_time_ends_a_recording() {
  Rig rig;
  rig.recorder.record(true, rig.now);
  rig.run(5000);
  rig.services.c.schoolTime = true;
  rig.run(100);
  TEST_ASSERT_EQUAL(Outcome::SchoolTime, rig.recorder.outcome());
}

void test_a_weak_battery_refuses_a_start_and_ends_a_recording_unless_a_cable_is_in() {
  Rig rig;
  rig.services.c.batteryMillivolts = 3599;
  TEST_ASSERT_EQUAL(Outcome::LowBattery, rig.recorder.record(false, rig.now));
  rig.services.c.externalPower = true;
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.record(false, rig.now));
  rig.run(1000);
  rig.services.c.batteryMillivolts = 3450;
  rig.run(1000);
  TEST_ASSERT_EQUAL(Recorder::State::Recording, rig.recorder.state());   // the cable carries it
  rig.services.c.externalPower = false;
  rig.run(100);
  TEST_ASSERT_EQUAL(Outcome::LowBattery, rig.recorder.outcome());
}

void test_a_battery_between_the_two_lines_lets_a_recording_run_on() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.services.c.batteryMillivolts = 3550;   // a recording draws the voltage down; it ends only at the lower line
  rig.run(2000);
  TEST_ASSERT_EQUAL(Recorder::State::Recording, rig.recorder.state());
  rig.services.c.batteryMillivolts = -1;     // not known: no reason to stop
  rig.run(2000);
  TEST_ASSERT_EQUAL(Recorder::State::Recording, rig.recorder.state());
}

void test_a_hundred_recordings_are_the_most_and_nothing_is_deleted_by_itself() {
  Rig rig;
  for (int i = 0; i < 100; ++i) rig.store.write("/memos/memo-" + std::to_string(1000 + i) + ".wav", wav::header(0) + "ab");
  TEST_ASSERT_EQUAL(Outcome::TooMany, rig.recorder.record(false, rig.now));
  TEST_ASSERT_EQUAL(100, rig.folder.list().size());
}

void test_a_full_card_refuses_a_start_and_ends_a_recording_before_the_reserve() {
  Rig rig;
  rig.store.setFreeBytes(Recorder::kCardReserveBytes + 30 * 32000);
  TEST_ASSERT_EQUAL(Outcome::CardFull, rig.recorder.record(false, rig.now));
  rig.store.setFreeBytes(Recorder::kCardReserveBytes + 70 * 32000);
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.record(true, rig.now));
  rig.run(120000);
  TEST_ASSERT_EQUAL(Outcome::CardFull, rig.recorder.outcome());
  const uint32_t kept = rig.headerData("20261217-143005.wav");
  TEST_ASSERT_TRUE(kept > 60 * 32000 && kept < 71 * 32000);
  // at most the last piece and what came during the pass that stopped go into the reserve
  TEST_ASSERT_TRUE(rig.store.freeBytes() >= Recorder::kCardReserveBytes - 2 * (int64_t)Recorder::kWriteBytes - 3200);
}

void test_a_card_that_refuses_a_write_twice_ends_the_recording() {
  Rig rig;
  rig.recorder.record(true, rig.now);
  rig.run(3000);
  rig.store.failAllWrites(true);
  rig.run(1000);
  TEST_ASSERT_EQUAL(Recorder::State::Recording, rig.recorder.state());   // the first refusal is tried again
  TEST_ASSERT_TRUE(rig.services.logged("refused a write, trying again"));
  rig.run(1000);
  TEST_ASSERT_EQUAL(Outcome::CardError, rig.recorder.outcome());
  TEST_ASSERT_FALSE(rig.sound.running());
}

void test_a_write_the_card_refuses_once_is_tried_again_and_nothing_is_lost() {
  Rig rig;
  rig.recorder.record(true, rig.now);
  rig.run(3000);
  rig.store.failAllWrites(true);
  rig.run(700);                                       // one write falls in here and is refused
  TEST_ASSERT_TRUE(rig.services.logged("refused a write, trying again"));
  rig.store.failAllWrites(false);
  rig.run(3300);
  TEST_ASSERT_EQUAL(Recorder::State::Recording, rig.recorder.state());
  rig.recorder.stop(Outcome::Saved);
  const std::string name = rig.recorder.memos().front().name;
  // Seven seconds of samples in the file, in order: the refused piece was written later, not dropped.
  TEST_ASSERT_EQUAL_UINT32(7 * 16000 * 2, rig.headerData(name));
  const std::string data = rig.file(name);
  for (size_t i = 1; i < 7 * 16000; i += 997)
    TEST_ASSERT_EQUAL_INT16((int16_t)(sampleAt(data, i - 1) + 1), sampleAt(data, i));
}

void test_a_codec_that_does_not_start_leaves_no_file() {
  Rig rig;
  rig.sound.failStart(true);
  TEST_ASSERT_EQUAL(Outcome::NoSound, rig.recorder.record(false, rig.now));
  TEST_ASSERT_EQUAL(0, rig.folder.list().size());
  TEST_ASSERT_EQUAL(Recorder::State::Idle, rig.recorder.state());
}

void test_a_sound_that_drops_out_ends_the_recording_and_keeps_it() {
  Rig rig;
  rig.recorder.record(true, rig.now);
  rig.run(2000);
  rig.sound.dropOut();
  rig.run(100);
  TEST_ASSERT_EQUAL(Outcome::NoSound, rig.recorder.outcome());
  TEST_ASSERT_EQUAL(2 * 32000, rig.headerData("20261217-143005.wav"));
}

void test_lost_samples_are_counted_in_the_log_not_hidden() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(1000);
  rig.sound.lose(4000);
  rig.run(1000);
  TEST_ASSERT_TRUE(rig.services.logged("4000 samples lost"));
}

void test_the_names_say_when_and_without_a_clock_they_are_numbered() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  rig.recorder.record(false, rig.now);   // the same second on the clock
  rig.run(60000);
  TEST_ASSERT_TRUE((rig.store.fileSize("/memos/20261217-143005-2.wav") >= 0));
  rig.services.time = {};
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  TEST_ASSERT_TRUE((rig.store.fileSize("/memos/memo-0001.wav") >= 0));
  TEST_ASSERT_TRUE((rig.store.fileSize("/memos/memo-0002.wav") >= 0));
}

void test_the_list_has_the_newest_first_with_its_length() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  rig.services.time.hour = 15;
  rig.recorder.record(false, rig.now);
  rig.recorder.extend();
  rig.run(120000);
  const std::vector<Recorder::Memo> memos = rig.recorder.memos();
  TEST_ASSERT_EQUAL(2, memos.size());
  TEST_ASSERT_EQUAL_STRING("20261217-153005.wav", memos[0].name.c_str());
  TEST_ASSERT_EQUAL(120, memos[0].seconds);
  TEST_ASSERT_TRUE(memos[0].when.known);
  TEST_ASSERT_EQUAL(15, memos[0].when.hour);
  TEST_ASSERT_EQUAL(60, memos[1].seconds);
}

void test_a_recording_cut_short_by_a_restart_is_put_right_at_the_next_start() {
  Rig rig;
  rig.store.write("/memos/20261217-090000.wav", wav::header(0) + std::string(64000, 'x'));
  rig.store.write("/memos/20261217-100000.wav", wav::header(0));   // a restart before the first sample
  rig.recorder.repair();
  TEST_ASSERT_EQUAL(64000, rig.headerData("20261217-090000.wav"));
  TEST_ASSERT_FALSE((rig.store.fileSize("/memos/20261217-100000.wav") >= 0));
  TEST_ASSERT_TRUE(rig.services.logged("cut short by a restart"));
}

void test_a_playback_gives_the_samples_in_order_and_ends_by_itself() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  const std::string name = "20261217-143005.wav";
  rig.sound.setRoom(8000);   // half a second in the buffer, as a slow speaker
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.play(name, rig.now));
  TEST_ASSERT_TRUE(rig.sound.playing());
  TEST_ASSERT_EQUAL(60, rig.recorder.playSeconds());
  for (int pass = 0; pass < 400 && rig.recorder.state() == Recorder::State::Playing; ++pass) {
    rig.sound.play(4000);
    rig.now += 250;
    rig.recorder.poll(rig.now);
  }
  TEST_ASSERT_EQUAL(Outcome::Played, rig.recorder.outcome());
  TEST_ASSERT_EQUAL(960000, rig.sound.heard().size());
  const std::string data = rig.file(name);
  bool same = true;
  for (size_t i = 0; i < rig.sound.heard().size(); i += 997) same = same && rig.sound.heard()[i] == sampleAt(data, i);
  TEST_ASSERT_TRUE(same);
}

void test_a_playback_starts_loud_and_its_volume_goes_from_0_to_7_like_a_call() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  TEST_ASSERT_EQUAL(Recorder::kDefaultVolume, rig.recorder.volume());
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.play("20261217-143005.wav", rig.now));
  TEST_ASSERT_EQUAL(12, rig.sound.gain());                // level 6: +12 dB
  TEST_ASSERT_TRUE(rig.recorder.changeVolume(+1));
  TEST_ASSERT_EQUAL(7, rig.recorder.volume());
  TEST_ASSERT_EQUAL(16, rig.sound.gain());                // at once, while it plays
  TEST_ASSERT_FALSE(rig.recorder.changeVolume(+1));       // the top
  TEST_ASSERT_EQUAL(7, rig.recorder.volume());
  for (int i = 0; i < 7; ++i) TEST_ASSERT_TRUE(rig.recorder.changeVolume(-1));
  TEST_ASSERT_EQUAL(0, rig.recorder.volume());
  TEST_ASSERT_EQUAL(-24, rig.sound.gain());               // quiet, never silent
  TEST_ASSERT_FALSE(rig.recorder.changeVolume(-1));
  rig.recorder.stop(Outcome::Stopped);
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.play("20261217-143005.wav", rig.now));
  TEST_ASSERT_EQUAL(0, rig.recorder.volume());            // kept for the next playback
  TEST_ASSERT_EQUAL(-24, rig.sound.gain());
}

void test_a_read_the_card_refuses_during_a_playback_is_tried_again_and_nothing_is_skipped() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  const std::string name = "20261217-143005.wav";
  rig.sound.setRoom(8000);
  rig.store.failNextReads(1);                              // the header: tried again at once
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.play(name, rig.now));
  for (int pass = 0; pass < 400 && rig.recorder.state() == Recorder::State::Playing; ++pass) {
    if (pass == 20 || pass == 90) rig.store.failNextReads(3);   // three passes without the card, twice
    rig.sound.play(4000);
    rig.now += 250;
    rig.recorder.poll(rig.now);
  }
  TEST_ASSERT_EQUAL(Outcome::Played, rig.recorder.outcome());
  TEST_ASSERT_EQUAL(960000, rig.sound.heard().size());     // the whole recording, not cut at a refusal
  const std::string data = rig.file(name);
  bool same = true;
  for (size_t i = 0; i < rig.sound.heard().size(); i += 997) same = same && rig.sound.heard()[i] == sampleAt(data, i);
  TEST_ASSERT_TRUE(same);
}

void test_a_card_that_stays_silent_ends_the_playback_after_two_seconds() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  rig.sound.setRoom(8000);
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.play("20261217-143005.wav", rig.now));
  rig.store.failNextReads(1000000);
  int passes = 0;
  for (; passes < 400 && rig.recorder.state() == Recorder::State::Playing; ++passes) {
    rig.sound.play(4000);
    rig.now += 250;
    rig.recorder.poll(rig.now);
  }
  TEST_ASSERT_EQUAL(Recorder::State::Idle, rig.recorder.state());
  TEST_ASSERT_TRUE(passes <= 12);                          // about 2 s, not the minute
  TEST_ASSERT_TRUE(rig.services.logged("the card stopped answering"));
}

void test_a_call_ends_a_playback_and_none_starts_during_one() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  rig.recorder.play("20261217-143005.wav", rig.now);
  rig.services.c.callActive = true;
  rig.recorder.poll(rig.now + 100);
  TEST_ASSERT_EQUAL(Outcome::Call, rig.recorder.outcome());
  TEST_ASSERT_FALSE(rig.sound.running());
  TEST_ASSERT_EQUAL(Outcome::Call, rig.recorder.play("20261217-143005.wav", rig.now));
}

void test_a_file_that_is_not_a_recording_is_not_played() {
  Rig rig;
  rig.store.write("/memos/other.wav", "RIFF but nothing more of a header");
  TEST_ASSERT_EQUAL(Outcome::BadFile, rig.recorder.play("other.wav", rig.now));
  TEST_ASSERT_EQUAL(Outcome::BadFile, rig.recorder.play("missing.wav", rig.now));
  TEST_ASSERT_EQUAL(Outcome::BadFile, rig.recorder.play("../config/secrets.toml", rig.now));
  TEST_ASSERT_EQUAL(0, rig.sound.starts());
}

void test_a_recording_is_deleted_but_not_the_one_that_runs() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  rig.recorder.record(true, rig.now);
  rig.run(1000);
  TEST_ASSERT_FALSE(rig.recorder.remove("20261217-143005-2.wav"));
  TEST_ASSERT_TRUE(rig.recorder.remove("20261217-143005.wav"));
  TEST_ASSERT_FALSE((rig.store.fileSize("/memos/20261217-143005.wav") >= 0));
  TEST_ASSERT_FALSE(rig.recorder.remove("../config/settings.toml"));
}

void test_a_delete_the_card_refuses_keeps_the_recording_and_says_so() {
  Rig rig;
  rig.recorder.record(false, rig.now);
  rig.run(60000);
  rig.store.failRemoves(true);
  TEST_ASSERT_FALSE(rig.recorder.remove("20261217-143005.wav"));
  TEST_ASSERT_EQUAL(Outcome::NotDeleted, rig.recorder.outcome());
  TEST_ASSERT_EQUAL(1, rig.recorder.memos().size());
  TEST_ASSERT_TRUE(rig.services.logged("20261217-143005.wav not deleted, the card refused"));
  rig.store.failRemoves(false);
  TEST_ASSERT_TRUE(rig.recorder.remove("20261217-143005.wav"));   // the second try works, and the word goes
  TEST_ASSERT_EQUAL(Outcome::None, rig.recorder.outcome());
  TEST_ASSERT_EQUAL(0, rig.recorder.memos().size());
}

void test_the_folder_takes_names_never_paths() {
  TEST_ASSERT_TRUE(Folder::validName("20261217-143005.wav"));
  TEST_ASSERT_FALSE(Folder::validName("../x.wav"));
  TEST_ASSERT_FALSE(Folder::validName("a/b.wav"));
  TEST_ASSERT_FALSE(Folder::validName(".hidden"));
  TEST_ASSERT_FALSE(Folder::validName(""));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_recording_takes_a_minute_and_is_a_complete_wav_file);
  RUN_TEST(test_the_card_is_written_in_pieces_not_at_every_pass);
  RUN_TEST(test_each_press_adds_a_minute);
  RUN_TEST(test_a_recording_until_stopped_runs_past_the_minute_until_stopped);
  RUN_TEST(test_a_long_recording_goes_to_files_of_ten_minutes_without_a_gap);
  RUN_TEST(test_a_recording_until_stopped_ends_at_the_parents_longest);
  RUN_TEST(test_a_call_ends_a_recording_and_keeps_what_was_recorded);
  RUN_TEST(test_nothing_starts_during_a_call_or_school_time);
  RUN_TEST(test_school_time_ends_a_recording);
  RUN_TEST(test_a_weak_battery_refuses_a_start_and_ends_a_recording_unless_a_cable_is_in);
  RUN_TEST(test_a_battery_between_the_two_lines_lets_a_recording_run_on);
  RUN_TEST(test_a_hundred_recordings_are_the_most_and_nothing_is_deleted_by_itself);
  RUN_TEST(test_a_full_card_refuses_a_start_and_ends_a_recording_before_the_reserve);
  RUN_TEST(test_a_card_that_refuses_a_write_twice_ends_the_recording);
  RUN_TEST(test_a_write_the_card_refuses_once_is_tried_again_and_nothing_is_lost);
  RUN_TEST(test_a_codec_that_does_not_start_leaves_no_file);
  RUN_TEST(test_a_sound_that_drops_out_ends_the_recording_and_keeps_it);
  RUN_TEST(test_lost_samples_are_counted_in_the_log_not_hidden);
  RUN_TEST(test_the_names_say_when_and_without_a_clock_they_are_numbered);
  RUN_TEST(test_the_list_has_the_newest_first_with_its_length);
  RUN_TEST(test_a_recording_cut_short_by_a_restart_is_put_right_at_the_next_start);
  RUN_TEST(test_a_playback_gives_the_samples_in_order_and_ends_by_itself);
  RUN_TEST(test_a_playback_starts_loud_and_its_volume_goes_from_0_to_7_like_a_call);
  RUN_TEST(test_a_read_the_card_refuses_during_a_playback_is_tried_again_and_nothing_is_skipped);
  RUN_TEST(test_a_card_that_stays_silent_ends_the_playback_after_two_seconds);
  RUN_TEST(test_a_call_ends_a_playback_and_none_starts_during_one);
  RUN_TEST(test_a_file_that_is_not_a_recording_is_not_played);
  RUN_TEST(test_a_recording_is_deleted_but_not_the_one_that_runs);
  RUN_TEST(test_a_delete_the_card_refuses_keeps_the_recording_and_says_so);
  RUN_TEST(test_the_folder_takes_names_never_paths);
  return UNITY_END();
}
