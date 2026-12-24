#pragma once

// The application core: what the device does, without a screen. A thin facade that owns the
// components, runs them in one fixed order per `poll()`, and offers the interface two things: the
// **entry points** it calls (dial, send, begin the SOS, switch cellular, ...) and a **read-only
// state** of plain data it draws from. The facade decides nothing itself; every rule lives in
// the component that owns it (see docs/app-behaviour.md).
//
// The core contains no sentence. Notices and system entries are codes with arguments, the network
// label is data, and the only text it produces is the body of an SMS, worded from the catalogs in
// the profile's SMS language. The interface words everything else when it draws.
//
// **The profile** is the core's own copy. Two settings may change while the device runs, because
// the child may change them in the options (message vibration, how visible a remote query is, the
// language of the screen);
// they last until the next start, since writing the configuration back is the configuration's job.
//
// **The time zone** of the profile sets the clock's offset from the epoch on every pass, so school
// time stays on the wall clock across the change of the clocks.
//
// The host calls `start()` once, `poll()` in the main loop, and `leaveSos()` when the SOS screen
// closes. It does the things only hardware can do: it sleeps the processor as the returned
// decision says, starts the radio when `takeRadioStartRequest()` says so, restarts the device when
// `restartRequested()` says so, and switches the device off when `powerOffRequested()` says so.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../hal/Clock.h"
#include "../hal/EventLog.h"
#include "../hal/GnssReceiver.h"
#include "../hal/Haptic.h"
#include "../hal/Modem.h"
#include "../hal/Power.h"
#include "../hal/RadioLink.h"
#include "../hal/Wifi.h"
#include "../i18n/Translator.h"
#include "Calls.h"
#include "Connectivity.h"
#include "Emergency.h"
#include "EmergencyMode.h"
#include "EmergencyRadio.h"
#include "DropLog.h"
#include "Logger.h"
#include "MessageStore.h"
#include "Messaging.h"
#include "Notices.h"
#include "Positioning.h"
#include "PowerCoordination.h"
#include "Profile.h"
#include "SchoolTime.h"
#include "WifiController.h"

class AppCore : private Messaging::Hooks {
public:
  // Everything the interface draws that comes from the core.
  struct State {
    // The wall clock as plain numbers: the interface draws a date and a time of day and has no
    // calendar of its own. Unknown until the network or the receiver has told the time.
    struct WallClock {
      bool known = false;
      int year = 0;
      int month = 0, day = 0;  // 1..12, 1..31
      int weekday = 0;         // 0 = Sunday .. 6 = Saturday
      int minuteOfDay = 0;     // 0 .. 1439
    };
    WallClock wall;
    bool clockByHand = false;   // somebody typed the time in (D-92)
    bool clockMaySet = false;   // see AppCore::clockMaySet()
    // Unix time (0 = unknown) and the seconds since the device started, for what the interface must
    // measure against "now": the age of a radio contact, how long a test has been waiting for a key.
    uint32_t epochUtc = 0;
    uint32_t uptimeSeconds = 0;
    // network
    Connectivity::NetworkLabel network;
    bool registered = false;
    int signalBars = 0;
    SimStatus sim = SimStatus::Unknown;
    VoiceStatus voice = VoiceStatus::Unknown;
    bool cellularEnabled = false;
    bool radioAttached = false;
    bool radioReady = false;  // the radio runs and knows at least one contact
    bool emergencyRadio = false;  // the radio's emergency is on: the SOS was used without a network and is not ended
    // The emergency mode (D-96) and what is chosen in it.
    struct EmergencyModeState {
      bool on = false;
      bool radio = false;        // the radio is wanted: it runs, or the host is starting it
      bool radioFailed = false;  // it was wanted and did not start
      bool search = false;       // the automatic search for a network
      uint32_t searchMinutes = 0;
      bool gps = false;
    };
    EmergencyModeState emergencyMode;
    int radioRssi = 0;        // dBm of the last message, 0 = unknown
    WifiPhase wifiPhase = WifiPhase::Off;
    WifiReason wifiReason = WifiReason::None;
    // What somebody needs to join: the network (or the device's own), the access point's password
    // (only for the device's screen), the address of the device and the minutes it stays on.
    std::string wifiSsid, wifiPassword, wifiAddress;
    uint32_t wifiSecondsLeft = 0;
    // messages and the notice line
    size_t unread = 0;
    size_t queued = 0;
    Notice notice;
    // calls
    ModemState callState = ModemState::Off;
    bool callActive = false;
    std::string callPeer;
    int volume = -1;
    bool volumeAdjustable = false;
    // emergency
    SosFlow::Phase sosPhase = SosFlow::Phase::Idle;
    uint32_t sosSecondsLeft = 0;
    int sosTapsLeft = 0;
    bool emergencyRunning = false;
    SosPing::Stage pingStage = SosPing::Stage::Idle;
    SosPing::Kind pingKind = SosPing::Kind::Emergency;
    int pingProgress = 0;
    uint32_t pingElapsedSeconds = 0;  // since the press, while the ping searches
    bool pingHasFix = false;          // the best position so far is valid
    unsigned pingAccuracyMeters = 0;  // of that position, by the one rule everywhere
    std::string pingPeer;             // the number the text goes to
    // school time and positioning
    bool schoolTime = false;
    int schoolTimeEndMinute = 0;
    bool positioningActive = false;
    // power
    int batteryPercent = -1;
    int batteryMillivolts = -1;
    int batteryMinutes = -1;
    ChargeState charge = ChargeState::Unknown;
    // A supply is attached, whatever the charger is doing: the charger's power-good bit, not the charge state.
    bool externalPower = false;
    bool modemAsleep = false;
    bool frontlight = false;
    bool powerOffRequested = false;
  };

  AppCore(Clock& clock, Power& power, Modem& modem, GnssReceiver& gnss, Haptic& haptic, EventLog& eventLog,
          i18n::Translator& translator, Profile profile);

  // Optional capabilities, before start(). The radio can also come later, once the host has
  // started it.
  void setRadio(RadioLink* radio);
  void setWifi(Wifi& wifi, WifiController::Random random);
  void attachMessageLog(MessageLog* log) { store_.attach(log); }

  // Restores the history, reads the trigger words, asks for the start-up fix.
  void start();
  // One pass of the main loop. Returns the decision on sleeping for the host.
  PowerDecision poll(bool displayOn, uint32_t nextRenderInMs);
  State state();
  // A time as the wall clock shows it in the clock's zone, for the time of a stored message; not
  // known for epoch 0 (a message that arrived before the time was known).
  State::WallClock wallClockOf(uint32_t epochUtc);

  // --- the clock by hand (D-92) ---
  // How long the device waits for the network or the satellites to tell the time before it offers to set it.
  static constexpr uint32_t kAskForTimeAfterSeconds = 180;
  // May somebody type the time in? When nobody has told it after those minutes, or to correct a time typed in
  // before. Never once a source has told it: school time rests on the clock.
  bool clockMaySet();
  // A date and a time of day as the wall clock has them; not known when there is no such date or time.
  static State::WallClock wallClockOn(int year, int month, int day, int minuteOfDay);
  // Sets the clock to this wall clock time in the device's zone. False, and nothing changes, when it may not.
  bool setClockByHand(const State::WallClock& wall);
  // The host says that a source has told the time: a time typed in is over.
  void noteTimeDelivered() { clockByHand_ = false; }

  // --- input ---
  void noteInput() { powerCoordination_.noteInput(); }

  // --- calls ---
  // The call state alone, for whoever asks every pass: state() reads the battery chips over I2C and costs
  // tens of milliseconds, which is why the loop never rested (decision D-31).
  ModemState callState() const { return calls_.state(); }
  bool dial(const std::string& number) { return calls_.call(number); }
  bool answer() { return calls_.answer(); }
  bool hangup() { return calls_.hangup(); }
  bool changeVolume(int delta) { return calls_.changeVolume(delta); }
  bool setDefaultVolume(int level) { return calls_.setDefaultVolume(level); }
  // Says "school time until ..." and returns true when school time is running.
  bool refuseInSchoolTime() { return calls_.refuseInSchoolTime(); }

  // --- messages ---
  bool send(const std::string& peer, const std::string& text) { return messaging_.sendText(peer, text); }
  // The child writes an SMS: only to a number the profile allows at this moment (`Profile::mayWriteTo`), so a draft to a
  // stranger that outlived the emergency mode stays a draft. False with a notice when it is refused.
  bool write(const std::string& peer, const std::string& text);
  bool sendRadio(const std::string& peer, const std::string& text) { return messaging_.sendRadioText(peer, text); }
  bool deleteMessage(uint32_t seq) { return messaging_.remove(seq); }
  void markAllRead() { store_.markAllRead(); }
  const MessageStore& history() const { return store_; }
  size_t radioPeerCount();
  bool radioPeer(size_t index, RadioPeer& out);

  // --- SOS ---
  // While the radio's emergency lasts, the SOS tile opens it again instead of a new choice, so that its
  // "End SOS" key is reached after the screen locked (D-62, D-65).
  bool beginSos(const std::string& target = std::string()) {
    if (emergencyRadio_.active()) return true;
    return emergency_.begin(target);
  }
  bool chooseSos(SosPing::Kind kind) { return emergency_.choose(kind); }
  bool tapSos() { return emergency_.tap(); }
  void leaveSos() { emergency_.leave(); }
  // The child ends the SOS on the device: the radio's emergency is over, the radio stops and save mode ends.
  // False when no emergency was on.
  bool endSos() { return emergencyRadio_.end(); }

  // --- positioning ---
  void setPositionPageOpen(bool open) { positioning_.want(Positioning::Reason::PositionPage, open); }
  void setTestPageOpen(bool open) { positioning_.want(Positioning::Reason::TestPage, open); }
  bool lastKnownFix(GnssFix& out, uint32_t* ageSeconds = nullptr) { return positioning_.lastKnownFix(out, ageSeconds); }

  // --- connectivity ---
  bool setCellularEnabled(bool on) { return emergencyMode_.active() ? emergencyMode_.setModem(on) : connectivity_.setCellularEnabled(on); }
  bool setWifiMode(WifiMode mode) { return connectivity_.setWifiMode(mode); }
  // The one Wi-Fi controller of the device: the screens switch it, the web service tells it about use and
  // reads its state. Null on a device without Wi-Fi.
  const WifiController* wifi() const { return wifi_.get(); }
  WifiController* wifiController() { return wifi_.get(); }
  bool requestRadioStart() { return emergencyMode_.active() ? emergencyMode_.setRadio(true) : connectivity_.requestRadioStart(); }
  // The radio off again, without a restart: what waits in the queue stays there (D-94). False during the radio's
  // emergency, which ends with the SOS (D-62).
  bool switchRadioOff() {
    if (emergencyMode_.active()) return emergencyMode_.setRadio(false);
    return !emergencyRadio_.active() && connectivity_.requestRadioStop();
  }
  // During the radio's emergency and in the emergency mode: look for the mobile network now (D-67). False when not in the emergency or the
  // modem is on already.
  bool searchMobileNetwork() { return connectivity_.searchNow(); }
  bool takeRadioStartRequest() { return connectivity_.takeRadioStartRequest(); }
  // The host stops the radio and detaches it with setRadio(nullptr) when this says so (once per request).
  bool takeRadioStopRequest() { return connectivity_.takeRadioStopRequest(); }
  // The host could not start the radio: an emergency that waited for it ends.
  void radioStartFailed() {
    emergencyRadio_.startFailed();
    emergencyMode_.radioStartFailed();
  }

  // --- the emergency mode (D-96) ---
  void startEmergencyMode() { emergencyMode_.start(); }
  bool endEmergencyMode() { return emergencyMode_.end(); }
  bool setEmergencySearch(bool on) { return emergencyMode_.setSearch(on); }
  bool setEmergencyGps(bool on) { return emergencyMode_.setGps(on); }
  // The host keeps the mode over a restart: it gives back at the start what this said before.
  std::string emergencyModeWords() const { return EmergencyMode::encode(emergencyMode_.choices()); }
  void restoreEmergencyMode(const std::string& words) { emergencyMode_.restore(words); }
  // True once after every change; a change the card did not take is put back with the second.
  bool takeUnsavedEmergencyMode() { return emergencyMode_.takeUnsaved(); }
  void noteEmergencyModeNotSaved() { emergencyMode_.noteNotSaved(); }

  void requestRestart() { connectivity_.requestRestart(); }
  // A restart the person holding the device asked for (the status page): the log says who, since the parents'
  // page and the console say it in their own lines. The log line lives here because screens hold no sentences.
  void requestRestartOnDevice() {
    log("Restart requested on the device");
    requestRestart();
  }
  bool restartRequested() const { return connectivity_.restartRequested(); }

  // --- power ---
  bool toggleFrontlight() { return powerCoordination_.toggleFrontlight(); }
  // The device locks: the light draws current and goes off.
  void setFrontlight(bool on) { powerCoordination_.setFrontlight(on); }
  void requestPowerOff() { powerCoordination_.requestPowerOff(); }
  bool powerOffRequested() const { return powerCoordination_.powerOffRequested(); }
  void notePowerOffFailed() { powerCoordination_.notePowerOffFailed(); }

  // --- settings the child may change at run time ---
  // Both methods set settingsNeedWrite() so the host can persist the change.
  void setMessageVibration(bool on);
  // Switches the language of the screen at once. False, and nothing changes, for a code that no
  // catalog has. The code is kept in the profile and applied again by start(); writing it to the
  // card is the configuration's job. The language of the SMS is not touched: it is the parents'.
  bool setInterfaceLanguage(const std::string& code);
  void setCommandNotice(CommandNotice notice);
  bool messageVibration() const { return profile_.messageVibration; }
  CommandNotice commandNotice() const { return profile_.commandNotice; }
  // True when setMessageVibration() or setCommandNotice() was called since the last
  // clearSettingsWrite(). The host calls ConfigWriter::writeSettings() then clears it.
  bool settingsNeedWrite() const { return settingsNeedWrite_; }
  void clearSettingsWrite() { settingsNeedWrite_ = false; }
  // The parents' page wrote settings.toml: it applies at the restart, and until then the host must not write
  // it from this profile, which would undo what they saved.
  void settingsReplacedOnCard() { settingsReplaced_ = true; }
  bool settingsWereReplacedOnCard() const { return settingsReplaced_; }

  // --- self test ---
  void playTestPattern(HapticPattern pattern) { haptic_.play(pattern); }

  const Profile& profile() const { return profile_; }

  // --- web interface ---
  // Writes a line to the log (via the Logger, which applies the log level).
  void log(const char* line) { logger_.log(line); }
  // Milliseconds since the start (the clock's uptime), for an app that says how long a piece of work took.
  uint64_t uptimeMillis() { return clock_.uptimeMillis(); }
  // The firmware version string, set by the host at startup.
  const std::string& firmware() const { return firmware_; }
  void setFirmware(const char* v) { firmware_ = v; }
  // Clock values for the state response.
  uint32_t epochUtc() { return clock_.epochUtc(); }
  int tzOffsetMinutes() { return clock_.tzOffsetMinutes(); }
  // The offset in force at `epochUtc`: the named zone of settings.toml when there is one (it has precedence over
  // the network's), else `fallbackMinutes`. The time sync asks this when it sets the clock, so that the line it
  // logs about it is already in local time.
  int zoneOffsetMinutes(uint32_t epochUtc, int fallbackMinutes) const;

private:
  // Messaging::Hooks
  bool startLocationReply(const std::string& phone) override { return emergency_.startLocationReply(phone); }
  bool smsSendFailed(const std::string& phone) override { return emergency_.noteSendFailed(phone); }

  void applyTimeZone();
  void configureTriggers();

  Clock& clock_;
  Modem& modem_;
  Haptic& haptic_;
  i18n::Translator& translator_;
  Profile profile_;
  bool settingsNeedWrite_ = false;
  bool clockByHand_ = false;
  bool settingsReplaced_ = false;
  std::string firmware_;
  Logger logger_;
  DropLog drops_;
  MessageStore store_;
  Notices notices_;
  SchoolTime school_;
  Positioning positioning_;
  Messaging messaging_;
  Calls calls_;
  Emergency emergency_;
  PowerCoordination powerCoordination_;
  std::unique_ptr<WifiController> wifi_;
  Connectivity connectivity_;
  EmergencyRadio emergencyRadio_;
  EmergencyMode emergencyMode_;
  RadioLink* radio_ = nullptr;
};
