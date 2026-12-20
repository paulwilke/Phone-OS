#include "apps/recorder/Recorder.h"

#include <algorithm>
#include <cstdio>

namespace apps {

namespace {
constexpr size_t kChunkSamples = 1024;

bool isWav(const std::string& name) { return name.size() > 4 && name.compare(name.size() - 4, 4, ".wav") == 0; }

std::string twoDigits(int v) {
  char s[4];
  std::snprintf(s, sizeof s, "%02d", v % 100);
  return s;
}
}  // namespace

const char* Recorder::outcomeName(Outcome outcome) {
  switch (outcome) {
    case Outcome::None: return "none";
    case Outcome::Saved: return "saved";
    case Outcome::Played: return "played";
    case Outcome::Stopped: return "stopped";
    case Outcome::Left: return "the page was left";
    case Outcome::Call: return "a call";
    case Outcome::SchoolTime: return "school time";
    case Outcome::LowBattery: return "the battery is low";
    case Outcome::CardFull: return "the card is full";
    case Outcome::TooMany: return "too many recordings";
    case Outcome::CardError: return "the card refused";
    case Outcome::NoSound: return "the codec did not start";
    case Outcome::LongestReached: return "the longest recording allowed";
    case Outcome::BadFile: return "not a recording";
    case Outcome::NotDeleted: return "not deleted";
  }
  return "?";
}

LocalTime Recorder::timeOfName(const std::string& name) {
  LocalTime t;
  int y, mo, d, h, mi, se;
  if (name.size() >= 19 && std::sscanf(name.c_str(), "%4d%2d%2d-%2d%2d%2d", &y, &mo, &d, &h, &mi, &se) == 6 && name[8] == '-') {
    t.known = true;
    t.year = y, t.month = mo, t.day = d, t.hour = h, t.minute = mi, t.second = se;
  }
  return t;
}

// The time it was made, so that the parents find a recording by when it was; without a clock, the next number.
std::string Recorder::newName() {
  const std::vector<Folder::Entry> entries = folder_.list();
  const auto taken = [&](const std::string& n) {
    return std::any_of(entries.begin(), entries.end(), [&](const Folder::Entry& e) { return e.name == n; });
  };
  const LocalTime t = services_.now();
  if (t.known) {
    const std::string base = std::to_string(t.year) + twoDigits(t.month) + twoDigits(t.day) + "-" + twoDigits(t.hour) +
                             twoDigits(t.minute) + twoDigits(t.second);
    std::string name = base + ".wav";
    for (int i = 2; taken(name); ++i) name = base + "-" + std::to_string(i) + ".wav";
    return name;
  }
  int highest = 0;
  for (const Folder::Entry& e : entries) {
    int n = 0;
    if (std::sscanf(e.name.c_str(), "memo-%d.wav", &n) == 1) highest = std::max(highest, n);
  }
  char name[24];
  std::snprintf(name, sizeof name, "memo-%04d.wav", highest + 1);
  return name;
}

Recorder::Outcome Recorder::refusal(const Conditions& c, bool recording) {
  if (c.callActive) return Outcome::Call;
  if (c.schoolTime) return Outcome::SchoolTime;
  if (recording && !c.externalPower && c.batteryMillivolts > 0 && c.batteryMillivolts < kStartMillivolts) return Outcome::LowBattery;
  return Outcome::None;
}

Recorder::Outcome Recorder::record(bool untilStopped, uint32_t nowMs) {
  if (state_ != State::Idle) stop(Outcome::Stopped);
  outcome_ = refusal(services_.conditions(), true);
  if (outcome_ != Outcome::None) return outcome_;
  int count = 0;
  for (const Folder::Entry& e : folder_.list()) count += isWav(e.name);
  if (count >= kMaxFiles) return outcome_ = Outcome::TooMany;
  const int64_t free = folder_.freeBytes();
  if (free >= 0 && free < kCardReserveBytes + (int64_t)(60 * wav::kBytesPerSecond)) return outcome_ = Outcome::CardFull;

  untilStopped_ = untilStopped;
  totalBytes_ = 0;
  if (!openPiece()) return outcome_ = Outcome::CardError;
  if (!sound_.startRecording(wav::kSampleRate)) {
    folder_.remove(file_);
    return outcome_ = Outcome::NoSound;
  }
  state_ = State::Recording;
  startMs_ = nowMs;
  lengthMs_ = kMinuteMs;
  lostReported_ = 0;
  writeRefused_ = false;
  services_.log("Recorder: recording " + file_ + (untilStopped ? " until stopped" : ""));
  return Outcome::None;
}

bool Recorder::openPiece() {
  file_ = newName();
  pending_.clear();
  pieceBytes_ = 0;
  return folder_.append(file_, wav::header(0));
}

void Recorder::extend() {
  if (state_ == State::Recording && !untilStopped_) lengthMs_ += kMinuteMs;
}

uint32_t Recorder::secondsLeft(uint32_t nowMs) const {
  if (state_ != State::Recording || untilStopped_) return 0;
  const uint32_t gone = nowMs - startMs_;
  return gone >= lengthMs_ ? 0 : (lengthMs_ - gone + 999) / 1000;
}

uint32_t Recorder::seconds() const {
  if (state_ == State::Playing) return (uint32_t)(played_ / wav::kBytesPerSecond);
  return (uint32_t)(totalBytes_ / wav::kBytesPerSecond);
}

// Takes what the sound task recorded into `pending_`, as little-endian bytes, the order of the file.
void Recorder::drain() {
  int16_t samples[kChunkSamples];
  for (;;) {
    const size_t n = sound_.read(samples, kChunkSamples);
    if (n == 0) break;
    for (size_t i = 0; i < n; ++i) {
      pending_.push_back((char)(samples[i] & 0xFF));
      pending_.push_back((char)((samples[i] >> 8) & 0xFF));
    }
    pieceBytes_ += 2 * n;
    totalBytes_ += 2 * n;
  }
}

bool Recorder::flush() {
  if (pending_.empty()) return true;
  if (!folder_.append(file_, pending_)) return false;
  pending_.clear();
  return true;
}

// Writes the lengths into the header of the present file; a file without a sample is not kept.
void Recorder::closePiece() {
  const uint32_t data = (uint32_t)(pieceBytes_ - pending_.size());
  if (data == 0) {
    folder_.remove(file_);
    return;
  }
  folder_.writeAt(file_, 4, wav::riffSize(data));
  folder_.writeAt(file_, 40, wav::dataSize(data));
}

void Recorder::endRecording(Outcome why) {
  sound_.stop();
  drain();
  // After two refusals the samples are not offered a third time: every refusal counts towards the card being
  // taken for gone (SdCard), which would cost the phone its logs until the card is found again.
  const bool written = why != Outcome::CardError && flush();
  closePiece();
  state_ = State::Idle;
  outcome_ = written ? why : (why == Outcome::CardFull ? why : Outcome::CardError);
  services_.log("Recorder: " + file_ + " ended after " + std::to_string(seconds()) + " s: " + outcomeName(outcome_));
}

void Recorder::stop(Outcome why) {
  if (state_ == State::Recording) {
    endRecording(why);
  } else if (state_ == State::Playing) {
    sound_.stop();
    out_.clear();
    state_ = State::Idle;
    outcome_ = why;
  }
}

void Recorder::poll(uint32_t nowMs) {
  lastPollMs_ = nowMs;
  if (state_ == State::Playing) {
    const Outcome refused = refusal(services_.conditions(), false);
    if (refused != Outcome::None) return stop(refused);
    feedPlayback(nowMs);
    if (playPos_ >= playEnd_ && out_.empty() && sound_.drained()) stop(Outcome::Played);
    return;
  }
  if (state_ != State::Recording) return;

  drain();
  if (sound_.lost() > lostReported_) {
    services_.log("Recorder: " + std::to_string(sound_.lost() - lostReported_) + " samples lost, the loop was held up");
    lostReported_ = sound_.lost();
  }
  if (pending_.size() >= kWriteBytes && (!writeRefused_ || nowMs - writeRefusedMs_ >= kWriteRetryMs)) {
    const int64_t free = folder_.freeBytes();
    if (free >= 0 && free < kCardReserveBytes) return endRecording(Outcome::CardFull);
    if (!flush()) {
      if (writeRefused_) return endRecording(Outcome::CardError);
      writeRefused_ = true;
      writeRefusedMs_ = nowMs;
      services_.log("Recorder: the card refused a write, trying again in a second");
    } else {
      writeRefused_ = false;
    }
  }

  const Conditions c = services_.conditions();
  if (c.callActive) return endRecording(Outcome::Call);
  if (c.schoolTime) return endRecording(Outcome::SchoolTime);
  if (!c.externalPower && c.batteryMillivolts > 0 && c.batteryMillivolts < kStopMillivolts) return endRecording(Outcome::LowBattery);
  if (!sound_.running()) return endRecording(Outcome::NoSound);

  if (!untilStopped_) {
    if (nowMs - startMs_ >= lengthMs_) endRecording(Outcome::Saved);
    return;
  }
  if (totalBytes_ >= (uint64_t)longestMinutes_ * 60 * wav::kBytesPerSecond) return endRecording(Outcome::LongestReached);
  // A new file every ten minutes, without a gap: the sound runs on, only the file changes.
  if (pieceBytes_ >= (uint64_t)kPieceSeconds * wav::kBytesPerSecond) {
    if (!flush()) return endRecording(Outcome::CardError);
    closePiece();
    if (!openPiece()) {
      state_ = State::Idle;
      sound_.stop();
      outcome_ = Outcome::CardError;
      return;
    }
    services_.log("Recorder: continues in " + file_);
  }
}

bool Recorder::changeVolume(int delta) {
  const int wanted = std::max(0, std::min(kMaxVolume, volume_ + delta));
  if (wanted == volume_) return false;
  volume_ = wanted;
  sound_.setPlaybackGain(kVolumeGainDb[volume_]);
  return true;
}

Recorder::Outcome Recorder::play(const std::string& name, uint32_t nowMs) {
  if (state_ != State::Idle) stop(Outcome::Stopped);
  outcome_ = refusal(services_.conditions(), false);
  if (outcome_ != Outcome::None) return outcome_;
  std::string head;
  uint32_t data = 0;
  const int64_t size = folder_.size(name);
  // The header is read up to three times: a card that refuses one read must not call a good recording bad.
  bool read = false;
  for (int attempt = 0; attempt < 3 && size >= 0 && !read; ++attempt) read = folder_.read(name, 0, head, wav::kHeaderBytes);
  if (size < 0 || !read || !wav::readable(head, data)) return outcome_ = Outcome::BadFile;
  file_ = name;
  playPos_ = wav::kHeaderBytes;
  playEnd_ = std::min<uint64_t>(wav::kHeaderBytes + data, (uint64_t)size);
  out_.clear();
  played_ = 0;
  readRefused_ = false;
  sound_.setPlaybackGain(kVolumeGainDb[volume_]);
  if (!sound_.startPlayback(wav::kSampleRate)) return outcome_ = Outcome::NoSound;
  state_ = State::Playing;
  feedPlayback(nowMs);
  return Outcome::None;
}

// Gives the sound what it takes, reading the file in pieces as it goes.
void Recorder::feedPlayback(uint32_t nowMs) {
  for (int round = 0; round < 8; ++round) {
    if (out_.size() < 2 && playPos_ < playEnd_) {
      std::string piece;
      const size_t want = (size_t)std::min<uint64_t>(kWriteBytes, playEnd_ - playPos_);
      if (!folder_.read(file_, playPos_, piece, want) || piece.empty()) {
        if (!readRefused_) {
          readRefused_ = true;
          readRefusedMs_ = nowMs;
        } else if (nowMs - readRefusedMs_ >= kReadGiveUpMs) {
          playPos_ = playEnd_;   // a card that stays silent ends the playback where it is
          services_.log("Recorder: the card stopped answering, " + file_ + " played to " + std::to_string(played_ / wav::kBytesPerSecond) + " s");
        }
        break;                   // what is in the buffer plays on; the read is tried again next pass
      }
      readRefused_ = false;
      playPos_ += piece.size();
      out_ += piece;
    }
    const size_t count = out_.size() / 2;
    if (count == 0) break;
    int16_t samples[kChunkSamples];
    const size_t n = std::min(count, kChunkSamples);
    for (size_t i = 0; i < n; ++i) samples[i] = (int16_t)((uint8_t)out_[2 * i] | ((uint8_t)out_[2 * i + 1] << 8));
    const size_t taken = sound_.write(samples, n);
    out_.erase(0, 2 * taken);
    played_ += 2 * taken;
    if (taken < n) break;   // the buffer is full: the rest next pass
  }
  if (out_.size() == 1) out_.clear();  // an odd byte at the end is no sample
}

bool Recorder::remove(const std::string& name) {
  if (state_ != State::Idle && name == file_) return false;
  if (!isWav(name)) return false;
  // Seen on the device on 2026-12-18: the card refused one delete in eleven during a brief hiccup, and the same
  // delete worked a minute later. The child is told, not left to wonder why the recording is still listed.
  if (!folder_.remove(name)) {
    outcome_ = Outcome::NotDeleted;
    services_.log("Recorder: " + name + " not deleted, the card refused");
    return false;
  }
  outcome_ = Outcome::None;
  services_.log("Recorder: deleted " + name);
  return true;
}

std::vector<Recorder::Memo> Recorder::memos() {
  std::vector<Memo> out;
  for (const Folder::Entry& e : folder_.list()) {
    if (!isWav(e.name) || (state_ == State::Recording && e.name == file_)) continue;
    Memo m;
    m.name = e.name;
    m.seconds = e.size > (int64_t)wav::kHeaderBytes ? (uint32_t)((e.size - wav::kHeaderBytes) / wav::kBytesPerSecond) : 0;
    m.when = timeOfName(e.name);
    out.push_back(std::move(m));
  }
  // The names of the clock sort by time; recordings without a clock come after them.
  std::sort(out.begin(), out.end(), [](const Memo& a, const Memo& b) {
    if (a.when.known != b.when.known) return a.when.known;
    return a.name > b.name;
  });
  return out;
}

void Recorder::repair() {
  for (const Folder::Entry& e : folder_.list()) {
    if (!isWav(e.name)) continue;
    if (e.size <= (int64_t)wav::kHeaderBytes) {
      folder_.remove(e.name);
      services_.log("Recorder: removed the empty " + e.name);
      continue;
    }
    std::string head;
    uint32_t data = 0;
    if (!folder_.read(e.name, 0, head, wav::kHeaderBytes) || !wav::readable(head, data)) continue;
    const uint32_t actual = (uint32_t)((e.size - wav::kHeaderBytes) & ~1LL);
    if (data == actual) continue;
    folder_.writeAt(e.name, 4, wav::riffSize(actual));
    folder_.writeAt(e.name, 40, wav::dataSize(actual));
    services_.log("Recorder: put right the length of " + e.name + ", cut short by a restart");
  }
}

}  // namespace apps
