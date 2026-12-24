#include "AppCore.h"

#include "Calendar.h"

AppCore::AppCore(Clock& clock, Power& power, Modem& modem, GnssReceiver& gnss, Haptic& haptic, EventLog& eventLog,
                 i18n::Translator& translator, Profile profile)
    : clock_(clock),
      modem_(modem),
      haptic_(haptic),
      translator_(translator),
      profile_(std::move(profile)),
      logger_(eventLog, profile_),
      drops_(logger_, [&clock] { return static_cast<uint32_t>(clock.uptimeMillis() / 1000); }),
      notices_(clock),
      school_(clock, profile_, logger_),
      positioning_(clock, power, gnss, logger_),
      messaging_(clock, modem, power, store_, profile_, school_, notices_, haptic, logger_, drops_),
      calls_(clock, modem, power, store_, profile_, school_, notices_, haptic, logger_, drops_),
      emergency_(clock, positioning_, messaging_, school_, store_, profile_, translator, haptic, logger_),
      powerCoordination_(clock, power, modem, profile_, notices_, logger_),
      connectivity_(clock, power, modem, profile_, notices_, powerCoordination_, logger_),
      emergencyRadio_(profile_, connectivity_, logger_),
      emergencyMode_(profile_, connectivity_, positioning_, emergencyRadio_, logger_) {
  messaging_.setHooks(this);
  emergency_.setRadioEmergency(&emergencyRadio_);
}

void AppCore::setRadio(RadioLink* radio) {
  radio_ = radio;
  messaging_.setRadio(radio);
  connectivity_.setRadio(radio);
}

void AppCore::setWifi(Wifi& wifi, WifiController::Random random) {
  wifi_ = std::make_unique<WifiController>(wifi, random);
  wifi_->configure(profile_.wifi);
  wifi_->setLog([this](const std::string& line) { logger_.log(line); });
  connectivity_.setWifi(wifi_.get());
}

// The trigger word of every language of the catalogs, so that a parent may write it in any of
// them, and the profile's extra words.
void AppCore::configureTriggers() {
  std::vector<std::string> triggers = translator_.textsInAllLanguages("sms.command.where");
  for (const std::string& word : profile_.extraTriggers) triggers.push_back(word);
  messaging_.configure(triggers);
}

void AppCore::setMessageVibration(bool on) {
  profile_.messageVibration = on;
  settingsNeedWrite_ = true;
}

void AppCore::setCommandNotice(CommandNotice notice) {
  profile_.commandNotice = notice;
  configureTriggers();
  settingsNeedWrite_ = true;
}

bool AppCore::setInterfaceLanguage(const std::string& code) {
  if (!translator_.select(code)) return false;
  profile_.interfaceLanguage = translator_.language();
  settingsNeedWrite_ = true;
  return true;
}

int AppCore::zoneOffsetMinutes(uint32_t epochUtc, int fallbackMinutes) const {
  if (!profile_.timeZone || epochUtc == 0) return fallbackMinutes;
  return tz::offsetMinutes(*profile_.timeZone, epochUtc);
}

void AppCore::applyTimeZone() {
  const uint32_t epoch = clock_.epochUtc();
  if (!profile_.timeZone || epoch == 0) return;
  clock_.setTzOffsetMinutes(zoneOffsetMinutes(epoch, clock_.tzOffsetMinutes()));
}

void AppCore::start() {
  if (!profile_.interfaceLanguage.empty()) translator_.select(profile_.interfaceLanguage);
  store_.restore();
  // One line for every start: a restore that stopped early once showed 35 unread messages on the lock screen
  // and left nothing in the log to explain it (F6 of the log analysis of 2026-10-16). "failed" keeps the
  // second form on every log level.
  const std::string restored = "restored " + std::to_string(store_.count()) + " (" + std::to_string(store_.unread()) +
                               " unread), " + std::to_string(store_.damagedLines()) + " damaged lines";
  if (store_.readStoppedEarly())
    log(("Messages: reading the log failed after " + std::to_string(store_.linesRead()) + " lines: " + restored +
         ", marks applied; the log is not written until it is read to the end")
            .c_str());
  else
    log(("Messages: " + restored).c_str());
  configureTriggers();
  applyTimeZone();
  positioning_.startStartupFix();
}

PowerDecision AppCore::poll(bool displayOn, uint32_t nextRenderInMs) {
  applyTimeZone();
  drops_.tick();

  // Anything the modem reports proves that it is awake.
  bool modemActive = messaging_.poll();
  modemActive = calls_.poll() || modemActive;
  if (modemActive) powerCoordination_.noteModemAwake();

  positioning_.poll();
  emergency_.poll();
  const bool sosRuns = emergency_.emergencyRunning();
  const bool sosWaits = messaging_.urgentWaiting();
  emergencyMode_.watchSos(sosRuns, sosWaits);
  connectivity_.setSosNeedsModem(sosRuns || sosWaits || emergency_.phase() != SosFlow::Phase::Idle);

  PowerCoordination::Needs needs;
  needs.callActive = calls_.modemBusy();
  const bool searching = emergency_.ping().active() || emergency_.phase() != SosFlow::Phase::Idle;
  connectivity_.setModemNeeded(needs.callActive || messaging_.hasWork() || searching);
  connectivity_.poll();
  needs.pendingWork = messaging_.hasWork() || searching;   // asked again: the modem may be off now
  // The chip is awake while the radio software runs, not only once it knows a contact: a radio that has
  // just started knows nobody yet and must not be put to sleep for that. Its supply is never cut (D-79).
  needs.radioUsable = connectivity_.radioAttached();
  needs.wifiActive = connectivity_.wifiActive();
  return powerCoordination_.apply(needs, displayOn, nextRenderInMs);
}

bool AppCore::write(const std::string& peer, const std::string& text) {
  if (profile_.mayWriteTo(peer)) return send(peer, text);
  notices_.set(NoticeKind::CallNotAllowed);   // "Number not allowed"
  return false;
}

size_t AppCore::radioPeerCount() { return radio_ ? radio_->peerCount() : 0; }

bool AppCore::radioPeer(size_t index, RadioPeer& out) { return radio_ && radio_->peerAt(index, out); }

AppCore::State::WallClock AppCore::wallClockOf(uint32_t epochUtc) {
  State::WallClock wall;
  if (epochUtc == 0) return wall;
  const calendar::LocalTime local = calendar::toLocal(epochUtc, clock_.tzOffsetMinutes());
  const calendar::Civil date = calendar::civilFromDays(local.days);
  wall.known = true;
  wall.year = date.year;
  wall.month = date.month;
  wall.day = date.day;
  wall.weekday = (local.weekday + 1) % 7;  // the calendar counts from Monday, the weekday words from Sunday
  wall.minuteOfDay = local.minuteOfDay;
  return wall;
}

bool AppCore::clockMaySet() {
  return clock_.epochUtc() == 0 ? clock_.uptimeSeconds() >= kAskForTimeAfterSeconds : clockByHand_;
}

AppCore::State::WallClock AppCore::wallClockOn(int year, int month, int day, int minuteOfDay) {
  State::WallClock wall;
  if (month < 1 || month > 12 || day < 1 || day > 31 || minuteOfDay < 0 || minuteOfDay >= 24 * 60) return wall;
  const int64_t days = calendar::daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
  if (calendar::civilFromDays(days).day != day) return wall;   // February 30 is a day in March
  const int64_t seconds = days * 86400;
  if (seconds < Clock::kEarliestEpoch || seconds >= Clock::kLatestEpoch) return wall;
  wall.known = true;
  wall.year = year;
  wall.month = month;
  wall.day = day;
  wall.weekday = (calendar::weekday(days) + 1) % 7;
  wall.minuteOfDay = minuteOfDay;
  return wall;
}

bool AppCore::setClockByHand(const State::WallClock& wall) {
  if (!wall.known || !clockMaySet()) return false;
  const int64_t local = calendar::daysFromCivil(wall.year, static_cast<unsigned>(wall.month), static_cast<unsigned>(wall.day)) * 86400 +
                        wall.minuteOfDay * 60;
  // The offset depends on the instant (summer time), and the instant on the offset: two rounds settle it, except in
  // the hour that does not exist at the change of the clocks.
  int offset = clock_.tzOffsetMinutes();
  for (int round = 0; round < 2; ++round) offset = zoneOffsetMinutes(static_cast<uint32_t>(local - offset * 60), offset);
  if (!clock_.setEpochUtc(static_cast<uint32_t>(local - offset * 60))) return false;
  clockByHand_ = true;
  applyTimeZone();   // before the line: it is stamped with the local time
  log("Clock: set by hand");
  return true;
}

AppCore::State AppCore::state() {
  State s;
  s.wall = wallClockOf(clock_.epochUtc());
  s.clockByHand = clockByHand_;
  s.clockMaySet = clockMaySet();
  s.epochUtc = clock_.epochUtc();
  s.uptimeSeconds = clock_.uptimeSeconds();
  s.network = connectivity_.networkLabel();
  s.registered = connectivity_.registered();
  s.signalBars = modem_.signalBars();
  s.sim = modem_.simStatus();
  s.voice = modem_.voiceStatus();
  s.cellularEnabled = connectivity_.cellularEnabled();
  s.radioAttached = connectivity_.radioAttached();
  s.emergencyRadio = emergencyRadio_.active();
  const EmergencyMode::Choices& mode = emergencyMode_.choices();
  if (mode.on) {
    s.emergencyMode.on = true;
    s.emergencyMode.radio = mode.radio;
    s.emergencyMode.radioFailed = emergencyMode_.radioFailed();
    s.emergencyMode.search = mode.search;
    s.emergencyMode.searchMinutes = connectivity_.emergencySearchMinutes();
    s.emergencyMode.gps = mode.gps;
  }
  if (radio_) {
    s.radioReady = radio_->ready();
    s.radioRssi = radio_->lastRssi();
  }
  if (wifi_) {
    s.wifiPhase = wifi_->phase();
    s.wifiReason = wifi_->reason();
    s.wifiSsid = wifi_->ssid();
    s.wifiPassword = wifi_->phase() == WifiPhase::AccessPoint ? wifi_->apPassword() : std::string();
    s.wifiAddress = wifi_->address();
    s.wifiSecondsLeft = wifi_->secondsLeft(clock_.uptimeSeconds());
  }
  s.unread = store_.unread();
  s.queued = messaging_.pending();
  s.notice = notices_.current();
  s.callState = calls_.state();
  s.callActive = calls_.active();
  s.callPeer = calls_.peer();
  s.volume = calls_.volume();
  s.volumeAdjustable = calls_.volumeAdjustable();
  s.sosPhase = emergency_.phase();
  s.sosSecondsLeft = emergency_.autoLeft();
  s.sosTapsLeft = emergency_.tapsLeft();
  s.emergencyRunning = emergency_.emergencyRunning();
  s.pingStage = emergency_.ping().stage();
  s.pingKind = emergency_.ping().kind();
  s.pingProgress = emergency_.ping().progress();
  s.pingElapsedSeconds = emergency_.ping().elapsed(clock_.uptimeSeconds());
  s.pingHasFix = emergency_.ping().best().valid;
  s.pingAccuracyMeters = s.pingHasFix ? SosPing::accuracyMeters(emergency_.ping().best().hdop) : 0;
  s.pingPeer = emergency_.ping().peer();
  s.schoolTime = school_.active(&s.schoolTimeEndMinute);
  s.positioningActive = positioning_.active();
  s.batteryPercent = powerCoordination_.batteryPercent();
  s.batteryMillivolts = powerCoordination_.batteryMillivolts();
  s.batteryMinutes = powerCoordination_.batteryMinutesRemaining();
  s.charge = powerCoordination_.chargeState();
  s.externalPower = powerCoordination_.externalPower();
  s.modemAsleep = powerCoordination_.modemAsleep();
  s.frontlight = powerCoordination_.frontlightOn();
  s.powerOffRequested = powerCoordination_.powerOffRequested();
  return s;
}
