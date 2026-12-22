#pragma once

// What the core tells an app (apps::Services, D-77), filled in from AppCore.
//
// The call state is read every time: an app must give way at once. The rest comes from AppCore::state(), which
// reads the battery chips over I2C and costs tens of milliseconds (D-31), so it is read at most every five
// seconds, and only while the app asks (a recording or a playback).

#include <string>

#include "app/AppCore.h"
#include "apps/Services.h"
#include "hal/Sound.h"

namespace boot {

class AppServices : public apps::Services {
public:
  static constexpr uint32_t kStateEveryMs = 5000;

  explicit AppServices(AppCore& core) : core_(core) {}

  // The loop's clock, set every pass before the app is polled.
  void setNow(uint32_t nowMs) { nowMs_ = nowMs; }

  apps::Conditions conditions() override {
    refresh();
    apps::Conditions c;
    const ModemState call = core_.callState();
    c.callActive = call == ModemState::Dialing || call == ModemState::RingingIn || call == ModemState::InCall;
    c.schoolTime = state_.schoolTime;
    c.externalPower = state_.externalPower;
    c.batteryMillivolts = state_.batteryMillivolts;
    return c;
  }

  apps::LocalTime now() override {
    refresh();
    apps::LocalTime t;
    if (state_.epochUtc == 0) return t;
    // The seconds go on between two readings of the state.
    const uint32_t epoch = state_.epochUtc + (nowMs_ - readMs_) / 1000;
    const AppCore::State::WallClock wall = core_.wallClockOf(epoch);
    if (!wall.known) return t;
    t.known = true;
    t.year = wall.year, t.month = wall.month, t.day = wall.day;
    t.hour = wall.minuteOfDay / 60, t.minute = wall.minuteOfDay % 60, t.second = (int)(epoch % 60);
    return t;
  }

  void log(const std::string& line) override { core_.log(line.c_str()); }
  uint32_t uptimeMs() override { return (uint32_t)core_.uptimeMillis(); }
  int32_t stackLeft() override { return stackLeft_ ? stackLeft_() : -1; }
  void running(const char* app, bool on) override {
    if (running_) running_(app, on);
  }

  // The host's measure of the loop's stack and its crash lock (Capabilities); without them neither is known.
  void setHost(int32_t (*stackLeft)(), void (*running)(const char*, bool)) {
    stackLeft_ = stackLeft;
    running_ = running;
  }

private:
  int32_t (*stackLeft_)() = nullptr;
  void (*running_)(const char*, bool) = nullptr;
  void refresh() {
    if (read_ && nowMs_ - readMs_ < kStateEveryMs) return;
    state_ = core_.state();
    readMs_ = nowMs_;
    read_ = true;
  }

  AppCore& core_;
  AppCore::State state_;
  uint32_t nowMs_ = 0;
  uint32_t readMs_ = 0;
  bool read_ = false;
};

// Behind the recorder when the device has no sound path (the simulator without one, a test): nothing starts.
class NoSound : public Sound {
public:
  bool startRecording(uint32_t) override { return false; }
  bool startPlayback(uint32_t) override { return false; }
  void stop() override {}
  bool running() const override { return false; }
  size_t read(int16_t*, size_t) override { return 0; }
  size_t write(const int16_t*, size_t) override { return 0; }
  bool drained() const override { return true; }
  uint32_t lost() const override { return 0; }
  void setPlaybackGain(int) override {}
};

}  // namespace boot
