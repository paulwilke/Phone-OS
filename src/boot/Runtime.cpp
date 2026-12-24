#include "Runtime.h"

namespace boot {

namespace {

std::string describe(const config::Diagnostic& diagnostic) {
  std::string line = std::string("config: ") + config::diagnosticName(diagnostic.code);
  for (const std::string& arg : diagnostic.args) line += " " + arg;
  return line;
}

// What the status page shows of the loader's report. A [mesh] section read as [radio] is left out: it works,
// and the card is rewritten with the new name at the next save, so there is nothing for the parents to do.
std::vector<ui::ConfigProblem> problemsOf(const std::vector<config::Diagnostic>& diagnostics) {
  using Code = config::Diagnostic::Code;
  std::vector<ui::ConfigProblem> problems;
  for (const config::Diagnostic& d : diagnostics) {
    ui::ConfigProblem problem;
    const auto arg = [&](size_t i) { return i < d.args.size() ? d.args[i] : std::string(); };
    // The loader names its three files by id ("settings") and a catalog by its path; the card has settings.toml.
    const auto file = [&] { const std::string name = arg(0); return !name.empty() && name[0] != '/' ? name + ".toml" : name; };
    switch (d.code) {
      case Code::MeshAlias: continue;
      case Code::MissingFile: case Code::UnreadableFile: case Code::OversizedFile: case Code::SyntaxError: case Code::UserCatalogError:
        problem.kind = ui::ConfigProblem::Kind::File;
        problem.file = file();
        break;
      case Code::UnknownKey: case Code::WrongType: case Code::OutOfRange: case Code::BadEnum: case Code::BadCatalogCode:
        problem.kind = ui::ConfigProblem::Kind::Setting;
        problem.file = file();
        problem.key = arg(1);
        break;
      case Code::ContactNoNumber: case Code::UnknownRole: case Code::BadQuietHours: case Code::NonCallTile: case Code::TileNoTarget:
        problem.kind = ui::ConfigProblem::Kind::Entry;
        break;
    }
    problems.push_back(std::move(problem));
  }
  return problems;
}

}  // namespace

config::ConfigLoader::Result Runtime::boot(const Capabilities& capabilities, i18n::Translator& translator,
                                           std::vector<config::Diagnostic>& diagnostics) {
  // The user's catalogs first, so that a language they bring can be the one the configuration asks for.
  config::ConfigLoader::loadUserCatalogs(capabilities.store, translator, diagnostics);
  config::ConfigLoader::Result loaded = config::ConfigLoader(capabilities.store).load();
  diagnostics.insert(diagnostics.end(), loaded.diagnostics.begin(), loaded.diagnostics.end());

  // A code nobody has leaves the translator on English, which is what it starts with.
  if (config::ConfigLoader::checkLanguages(loaded.profile, translator, diagnostics))
    translator.select(loaded.profile.interfaceLanguage);
  return loaded;
}

Runtime::Runtime(const Capabilities& capabilities, i18n::Translator& translator, uint32_t nowMs)
    : caps_(capabilities),
      translator_(translator),
      loaded_(boot(capabilities, translator, diagnostics_)),
      core_(capabilities.clock, capabilities.power, capabilities.modem, capabilities.gnss, capabilities.haptic,
            capabilities.log, translator, loaded_.profile),
      emergencyModeFile_(capabilities.store, core_),
      stack_(ui::screen::kHome),
      home_(ui::ScreenContext{core_, translator, stack_, session_, capabilities.motion != nullptr,
                              PHONE_OS_APP_RECORDER && capabilities.sound != nullptr, PHONE_OS_APP_READER != 0}),
      lock_(ui::ScreenContext{core_, translator, stack_, session_}),
      clock_(ui::ScreenContext{core_, translator, stack_, session_}),
      setClock_(ui::ScreenContext{core_, translator, stack_, session_}),
      phone_(ui::ScreenContext{core_, translator, stack_, session_}),
      number_(ui::ScreenContext{core_, translator, stack_, session_}),
      call_(ui::ScreenContext{core_, translator, stack_, session_}),
      messages_(ui::ScreenContext{core_, translator, stack_, session_}),
      compose_(ui::ScreenContext{core_, translator, stack_, session_}),
      recipient_(ui::ScreenContext{core_, translator, stack_, session_}),
      sos_(ui::ScreenContext{core_, translator, stack_, session_}),
      settings_(ui::ScreenContext{core_, translator, stack_, session_}),
      power_(ui::ScreenContext{core_, translator, stack_, session_}),
      wifiPage_(ui::ScreenContext{core_, translator, stack_, session_}),
      net_(ui::ScreenContext{core_, translator, stack_, session_}),
      status_(ui::ScreenContext{core_, translator, stack_, session_}, ui::DeviceInfo{capabilities.firmware, capabilities.hardware, problemsOf(diagnostics_)}),
      language_(ui::ScreenContext{core_, translator, stack_, session_}),
      gnssPage_(ui::ScreenContext{core_, translator, stack_, session_}),
      radioPage_(ui::ScreenContext{core_, translator, stack_, session_}),
      emergencyModePage_(ui::ScreenContext{core_, translator, stack_, session_}),
      motionSource_(capabilities.motion),
      motion_(ui::ScreenContext{core_, translator, stack_, session_}, motionSource_),
      selfTest_(ui::ScreenContext{core_, translator, stack_, session_}),
      web_(capabilities.tcp, capabilities.store, capabilities.assets, core_, translator),
#if PHONE_OS_ANY_APP
      appServices_(core_),
#endif
#if PHONE_OS_APP_RECORDER
      recorderFolder_(capabilities.store, "/memos"),
      recorder_(capabilities.sound ? *capabilities.sound : static_cast<Sound&>(noSound_), recorderFolder_, appServices_),
      recorderView_(recorder_, translator),
      recorderPage_(ui::ScreenContext{core_, translator, stack_, session_}, recorderView_),
#endif
#if PHONE_OS_APP_READER
      readerFolder_(capabilities.store, "/books", apps::Folder::Names::Unicode),
      reader_(readerFolder_, appServices_),
      readerView_(reader_, translator),
      readerPage_(ui::ScreenContext{core_, translator, stack_, session_}, readerView_),
#endif
      lastFrameMs_(nowMs) {
#if PHONE_OS_ANY_APP
  appServices_.setHost(capabilities.stackLeft, capabilities.appRunning);
#endif
  core_.setFirmware(capabilities.firmware);
  if (capabilities.radio) core_.setRadio(capabilities.radio);
  core_.setWifi(capabilities.wifi, capabilities.random);
  // Before start(): the history is read back from its file there.
  if (capabilities.messageLog) core_.attachMessageLog(capabilities.messageLog);
  core_.start();
  // The page's catalogs on the card are read when the page needs them (Translator::ensureWeb()).
  translator.setWebUserSource([this](i18n::Translator&) { loadUserWebCatalogs(); });
  for (const config::Diagnostic& diagnostic : diagnostics_) core_.log(describe(diagnostic).c_str());

  stack_.add(ui::screen::kHome, home_);
  stack_.add(ui::screen::kLock, lock_);
  stack_.add(ui::screen::kClock, clock_);
  stack_.add(ui::screen::kSetClock, setClock_);
  stack_.add(ui::screen::kPhone, phone_);
  stack_.add(ui::screen::kNumber, number_);
  stack_.add(ui::screen::kCall, call_);
  stack_.add(ui::screen::kMessages, messages_);
  stack_.add(ui::screen::kCompose, compose_);
  stack_.add(ui::screen::kRecipient, recipient_);
  stack_.add(ui::screen::kSos, sos_);
  stack_.add(ui::screen::kSettings, settings_);
  stack_.add(ui::screen::kPower, power_);
  stack_.add(ui::screen::kWifi, wifiPage_);
  stack_.add(ui::screen::kNet, net_);
  stack_.add(ui::screen::kStatus, status_);
  stack_.add(ui::screen::kLanguage, language_);
  stack_.add(ui::screen::kGnss, gnssPage_);
  stack_.add(ui::screen::kRadio, radioPage_);
  stack_.add(ui::screen::kEmergencyMode, emergencyModePage_);
  stack_.add(ui::screen::kMotion, motion_);
  stack_.add(ui::screen::kSelfTest, selfTest_);
#if PHONE_OS_APP_RECORDER
  stack_.add(ui::screen::kRecorder, recorderPage_);
  recorder_.setLongestMinutes((uint32_t)loaded_.profile.recorder.longestMinutes);
  // A recording a restart cut short gets its length now; only when the parents have the recorder on.
  if (loaded_.profile.recorder.enabled && capabilities.sound) recorder_.repair();
#endif
#if PHONE_OS_APP_READER
  stack_.add(ui::screen::kReader, readerPage_);
#endif
  stack_.setLockScreen(ui::screen::kLock);
  stack_.setAutoLockSeconds(kAutoLockSeconds);
  // The three keys under the screen act the same on every screen, like the home key of a phone.
  stack_.setHardwareKey(ui::Key::Home, [](ui::Navigation& nav) { nav.home(); });
  stack_.setHardwareKey(ui::Key::Inbox, [](ui::Navigation& nav) { nav.open(ui::screen::kMessages); });
  stack_.setHardwareKey(ui::Key::Compose, [](ui::Navigation& nav) { nav.open(ui::screen::kRecipient); });
  stack_.begin(nowMs / 1000);
}

PowerDecision Runtime::step(uint32_t nowMs) {
  const bool due = frameDue_ || nowMs - lastFrameMs_ >= kFrameIntervalMs;
  emergencyModeFile_.poll(nowMs);   // before the core: a mode that was on holds from the first pass (D-94)
  const uint32_t untilFrame = due ? 0 : kFrameIntervalMs - (nowMs - lastFrameMs_);
  // The panel keeps its picture without current, so "the display is on" means somebody may be looking:
  // not while the device is locked, which is how it goes into the pocket.
  PowerDecision decision = core_.poll(!stack_.locked(), untilFrame);
#if PHONE_OS_ANY_APP
  appServices_.setNow(nowMs);
#endif
#if PHONE_OS_APP_READER
  reader_.poll(nowMs);   // school time, the titles of new books, the minute's save (D-83)
#endif
#if PHONE_OS_APP_RECORDER
  // The recorder moves its samples every pass. While it records or plays the processor stays awake for the
  // sound task; the modem may still sleep, which is why this is not "pending work" (D-77).
  recorder_.poll(nowMs);
  if (recorder_.needsCpu()) {
    decision.cpuMaySleep = false;
    stack_.stillInUse(nowMs / 1000);
  }
#endif
  web_.poll(nowMs / 1000);
  persistSettings();
  followCalls(nowMs);
  stack_.poll(nowMs / 1000);
  if (due) {
    render();
    lastFrameMs_ = nowMs;
  }
  return decision;
}

Runtime::~Runtime() {
  // This start's card goes with it: the next one reads its own.
  translator_.setWebUserSource(nullptr);
  translator_.releaseWeb();
}

// What the child changed on a page (message vibration, the language, the notice of a remote query) goes
// back to settings.toml on the card; the core only says that there is something to write.
void Runtime::persistSettings() {
  if (!core_.settingsNeedWrite()) return;
  core_.clearSettingsWrite();
  // A settings.toml that was not read at the start may hold the parents' settings, and one their page wrote since
  // holds their newest: the change applies until the restart, and the file stays as it is (issue 113).
  if (!loaded_.settingsMayBeSaved || core_.settingsWereReplacedOnCard()) {
    if (!settingsKeptLogged_)
      core_.log(loaded_.settingsMayBeSaved ? "config: settings.toml was written by the parents' page, a change is kept until the restart and not saved"
                                           : "config: settings.toml was not read at the start, a change is kept until the restart and not saved");
    settingsKeptLogged_ = true;
    return;
  }
  if (!config::ConfigWriter(caps_.store).writeSettings(core_.profile())) core_.log("config: settings.toml could not be written");
}

void Runtime::loadUserWebCatalogs() {
  std::vector<config::Diagnostic> problems;
  config::ConfigLoader::loadUserWebCatalogs(caps_.store, translator_, problems);
  for (const config::Diagnostic& diagnostic : problems) core_.log(describe(diagnostic).c_str());
}

void Runtime::input(const ui::Input& in, uint32_t nowMs) {
  if (!stack_.takes(in)) return;   // a Shift tapped alone on a screen without a use for it: no input at all
  core_.noteInput();
  stack_.handle(in, nowMs / 1000);
  persistSettings();
  emergencyModeFile_.poll(nowMs);
  frameDue_ = true;
}

bool Runtime::setLanguage(const std::string& code) {
  if (!translator_.select(code)) return false;
  frameDue_ = true;
  return true;
}

void Runtime::render() {
  caps_.display.beginFrame();
  stack_.render(caps_.display);
  caps_.display.endFrame();
  frameDue_ = false;
}

// A call that comes in takes the screen, even from the lock; the page is taken away again when the
// call is over. A call the child started is on the screen because the phone page opened it, and
// stays until the child has read how it ended (ui/screens/CallScreen.h).
void Runtime::followCalls(uint32_t nowMs) {
  const ModemState call = core_.callState();   // not state(): that reads the battery chips, every pass (D-31)
  if (call == ModemState::RingingIn && !callInterrupt_ && stack_.visibleId() != ui::screen::kCall) {
    stack_.interrupt(ui::screen::kCall, nowMs / 1000);
    callInterrupt_ = true;
    frameDue_ = true;
  } else if (callInterrupt_ && call != ModemState::RingingIn && call != ModemState::InCall) {
    stack_.endInterrupt(ui::screen::kCall);
    callInterrupt_ = false;
    frameDue_ = true;
  }
}

}  // namespace boot
