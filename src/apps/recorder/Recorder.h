#pragma once

// The voice recorder's logic (D-77): recordings as WAV files in /memos on the card, a playback through the
// speaker. No words and no drawing here (RecorderView), no device (hal/Sound.h, apps::Folder).
//
// The owner's rules (2026-12-17): a recording takes a minute, and each press adds a minute; before the start the
// child may choose to record until stopped, up to the longest the parents allow ([recorder] longest_minutes).
// The files are fetched over the cable or the parents' page; nothing is ever sent over the mobile network.
//
// The phone comes first. A call, the parents' school time or a weak battery end a recording and keep what was
// recorded; none of them lets one start. Leaving the page ends it too, so a recording never runs in the background
// (RecorderView). The battery lines are the recorder's own: the reserve of D-71 counts only in standby, and a
// recording is not standby.

#include <cstdint>
#include <string>
#include <vector>

#include "apps/Services.h"
#include "apps/recorder/Wav.h"
#include "hal/Sound.h"

namespace apps {

class Recorder {
public:
  static constexpr int kMaxFiles = 100;              // the parents' file list holds about 200 lines (12 KB)
  static constexpr int kStartMillivolts = 3600;      // on the battery: no new recording below
  static constexpr int kStopMillivolts = 3500;       // on the battery: a recording stops below
  static constexpr uint32_t kMinuteMs = 60000;
  static constexpr uint32_t kPieceSeconds = 600;     // a long recording goes to files of 10 minutes
  static constexpr int64_t kCardReserveBytes = 8LL * 1024 * 1024;  // the logs and the messages keep room
  static constexpr size_t kWriteBytes = 16384;       // the card is written in pieces of this size
  // A write the card refused is tried once more this much later, with the samples kept meanwhile; a second
  // refusal ends the recording. Seen on the device on 2026-12-18: one refused write in five recordings, while
  // the modem registered, ended a recording after 8 s.
  static constexpr uint32_t kWriteRetryMs = 1000;
  static constexpr uint32_t kDefaultLongestMinutes = 120;
  // The playback's volume, 0 to 7 like a call's (Calls::kMaxVolume), and its gain in dB at each level. Starts at
  // 6: at the codec's 0 dB a recording was too quiet from the speaker and only well heard held to the ear (the
  // owner, 2026-12-20). The top leaves room to the codec's +32 dB; a loud recording clips there first.
  static constexpr int kMaxVolume = 7;
  static constexpr int kDefaultVolume = 6;
  static constexpr int kVolumeGainDb[kMaxVolume + 1] = {-24, -18, -12, -6, 0, 6, 12, 16};
  // A read the card refuses during a playback is tried again on the next passes; the playback ends only when the
  // card gives nothing for this long. The buffer holds 8 s. Seen on the device on 2026-12-20: about one read in
  // thirty refused, each one answered on the next try; a single refusal had ended the playback where it was.
  static constexpr uint32_t kReadGiveUpMs = 2000;

  enum class State : uint8_t { Idle, Recording, Playing };
  // Why a recording or a playback did not start, or why it ended.
  enum class Outcome : uint8_t {
    None,           // nothing to say (it runs, or nothing happened yet)
    Saved,          // a recording ended as wanted and is on the card
    Played,         // a playback reached its end
    Stopped,        // the child stopped a playback
    Left,           // the page was left: a recording is saved
    Call,           // a call came or runs
    SchoolTime,
    LowBattery,
    CardFull,
    TooMany,        // kMaxFiles recordings: delete some first
    CardError,      // no card, or it refused a write
    NoSound,        // the codec did not start
    LongestReached, // a recording until stopped reached the parents' longest
    BadFile,        // not a recording this recorder can play
    NotDeleted,     // the card refused to delete a recording; it is still there
  };

  struct Memo {
    std::string name;
    uint32_t seconds = 0;
    LocalTime when;  // from the name; not known for a recording made before the clock was set
  };

  Recorder(Sound& sound, Folder& folder, Services& services) : sound_(sound), folder_(folder), services_(services) {}

  void setLongestMinutes(uint32_t minutes) { longestMinutes_ = minutes > 0 ? minutes : kDefaultLongestMinutes; }

  // Starts a recording of a minute, or one until stopped. Outcome::None when it runs.
  Outcome record(bool untilStopped, uint32_t nowMs);
  // One minute more (a recording of minutes only).
  void extend();
  Outcome play(const std::string& name, uint32_t nowMs);
  // Ends what runs, for `why`; a recording is saved whatever the reason.
  void stop(Outcome why);
  // False when it was not deleted; for a recording the card refused, the outcome says NotDeleted, so that the
  // page can say why it is still listed (issue 109).
  bool remove(const std::string& name);
  // The recordings, the newest first.
  std::vector<Memo> memos();
  // Every loop pass: moves the samples, writes the card, watches the rules.
  void poll(uint32_t nowMs);
  // Once at start: puts right the headers of recordings a restart cut short, removes empty ones.
  void repair();

  State state() const { return state_; }
  bool untilStopped() const { return untilStopped_; }
  // A recording of minutes: the seconds to its end, at `nowMs`.
  uint32_t secondsLeft(uint32_t nowMs) const;
  // The time of the last poll(), for a page that has no clock of its own.
  uint32_t lastPollMs() const { return lastPollMs_; }
  // A recording: the seconds recorded, all its files together. A playback: the seconds played.
  uint32_t seconds() const;
  // A playback: the length of the file.
  uint32_t playSeconds() const { return (uint32_t)((playEnd_ - wav::kHeaderBytes) / wav::kBytesPerSecond); }
  const std::string& file() const { return file_; }
  // Why the last start was refused or the last recording or playback ended.
  Outcome outcome() const { return outcome_; }
  void clearOutcome() { outcome_ = Outcome::None; }
  // The playback's volume, 0 to kMaxVolume; kept until the device restarts.
  int volume() const { return volume_; }
  // One step louder (+1) or quieter (-1); false at either end, where nothing changes.
  bool changeVolume(int delta);
  // The device must not go to light sleep: the sound task and the buffer need the processor.
  bool needsCpu() const { return state_ != State::Idle; }

  static LocalTime timeOfName(const std::string& name);
  // The outcome in the words of the log.
  static const char* outcomeName(Outcome outcome);

private:
  Outcome refusal(const Conditions& c, bool recording);
  std::string newName();
  bool openPiece();
  bool flush();
  void closePiece();
  void drain();
  void endRecording(Outcome why);
  void feedPlayback(uint32_t nowMs);

  Sound& sound_;
  Folder& folder_;
  Services& services_;
  uint32_t longestMinutes_ = kDefaultLongestMinutes;

  uint32_t lastPollMs_ = 0;
  State state_ = State::Idle;
  Outcome outcome_ = Outcome::None;
  std::string file_;
  // recording
  bool untilStopped_ = false;
  uint32_t startMs_ = 0;
  uint32_t lengthMs_ = 0;          // a recording of minutes: how long it lasts, one minute per press
  std::string pending_;            // samples not yet on the card
  uint64_t pieceBytes_ = 0;        // samples in the present file, written and pending
  uint64_t totalBytes_ = 0;        // samples of the whole recording
  uint32_t lostReported_ = 0;
  bool writeRefused_ = false;      // the last write was refused; it is tried again after kWriteRetryMs
  uint32_t writeRefusedMs_ = 0;
  // playback
  int volume_ = kDefaultVolume;
  bool readRefused_ = false;       // the last read of a playback was refused; tried again on the next pass
  uint32_t readRefusedMs_ = 0;     // when the refusals began
  uint64_t playPos_ = 0;           // the next byte of the file to read
  uint64_t playEnd_ = 0;
  std::string out_;                // read from the card, not yet taken by the sound
  uint64_t played_ = 0;            // bytes given to the sound
};

}  // namespace apps
