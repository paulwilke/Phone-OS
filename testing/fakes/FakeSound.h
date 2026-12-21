#pragma once

// A scripted microphone and speaker (hal/Sound.h).
//   hear(count, value)       the microphone picks up `count` samples of `value` (a recording reads them)
//   tone(ms)                 `ms` of a recording at 16 per millisecond, counting up, so a test finds a gap or a swap
//   play(count)              the speaker plays `count` samples of what was written; heard() collects them
//   setRoom(samples)         how much the playback buffer takes (default: a lot)
//   failStart(bool)          the codec does not answer
//   dropOut()                the sound stops by itself (a driver that failed)
//   lose(count)              `count` samples were lost (the loop was held up)
// Reading back: recording(), playing(), starts(), heard(), rate(), gain() (the last setPlaybackGain).

#include <algorithm>
#include <cstdint>
#include <deque>
#include <vector>

#include <hal/Sound.h>

class FakeSound : public Sound {
public:
  bool startRecording(uint32_t sampleRate) override { return start(sampleRate, true); }
  bool startPlayback(uint32_t sampleRate) override { return start(sampleRate, false); }
  void stop() override {
    running_ = false;
    buffer_.clear();
  }
  bool running() const override { return running_; }

  size_t read(int16_t* out, size_t max) override {
    const size_t n = std::min(max, mic_.size());
    for (size_t i = 0; i < n; ++i) {
      out[i] = mic_.front();
      mic_.pop_front();
    }
    return n;
  }
  size_t write(const int16_t* samples, size_t count) override {
    if (!running_ || recording_) return 0;
    const size_t n = std::min(count, room_ > buffer_.size() ? room_ - buffer_.size() : 0);
    buffer_.insert(buffer_.end(), samples, samples + n);
    return n;
  }
  bool drained() const override { return buffer_.empty(); }
  uint32_t lost() const override { return lost_; }
  void setPlaybackGain(int decibels) override { gain_ = decibels; }

  void hear(size_t count, int16_t value) {
    if (running_ && recording_) mic_.insert(mic_.end(), count, value);
  }
  void tone(uint32_t ms) {
    if (!running_ || !recording_) return;
    for (uint32_t i = 0; i < ms * 16; ++i) mic_.push_back((int16_t)(next_++ & 0x7FFF));
  }
  void play(size_t count) {
    const size_t n = std::min(count, buffer_.size());
    heard_.insert(heard_.end(), buffer_.begin(), buffer_.begin() + n);
    buffer_.erase(buffer_.begin(), buffer_.begin() + n);
  }
  void setRoom(size_t samples) { room_ = samples; }
  void failStart(bool fail) { failStart_ = fail; }
  void dropOut() { running_ = false; }
  void lose(uint32_t count) { lost_ += count; }

  bool recording() const { return running_ && recording_; }
  bool playing() const { return running_ && !recording_; }
  int starts() const { return starts_; }
  const std::vector<int16_t>& heard() const { return heard_; }
  uint32_t rate() const { return rate_; }
  int gain() const { return gain_; }

private:
  bool start(uint32_t sampleRate, bool recording) {
    if (failStart_) return false;
    ++starts_;
    rate_ = sampleRate;
    running_ = true;
    recording_ = recording;
    lost_ = 0;
    buffer_.clear();
    return true;
  }

  bool running_ = false;
  bool recording_ = false;
  bool failStart_ = false;
  int starts_ = 0;
  uint32_t rate_ = 0;
  uint32_t lost_ = 0;
  uint32_t next_ = 0;
  int gain_ = 0;
  size_t room_ = 1u << 20;
  std::deque<int16_t> mic_;
  std::deque<int16_t> buffer_;
  std::vector<int16_t> heard_;
};
