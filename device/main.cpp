// The firmware: the capabilities of the board wired into boot::Runtime exactly as sim/main.cpp wires the
// fakes into it for the simulator (docs/hardware/device.md). The loop is the host's duties that only hardware can do:
// read the keys and the touch, run the modem and the receiver, feed the clock, carry out the power logic's
// decision on sleeping, restart and switch off when asked, and start and stop the radio when the application asks.
// The radio (MeshCore, device/MeshCoreRadio) is created only on the application's request: the SOS without a
// mobile network (D-62), or the radio page where the profile allows it. It is destroyed again when the emergency
// ends, and its chip goes back to sleep; its rail is never switched (D-79).
//
// The USB console is the processor's own USB port. Opening the serial port from a computer resets the ESP32,
// and nothing here waits for a computer to open it: output that nobody takes is dropped.

#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <esp_system.h>

#include <memory>
#include <cstring>

#include <boot/Runtime.h>
#include <board/BatteryDiagnostic.h>
#include <board/BoardGnss.h>
#include <board/BoardHaptic.h>
#include <board/BoardMotion.h>
#include <board/BoardPower.h>
#include <board/BoardTcpServer.h>
#include <board/BoardWifi.h>
#include <board/Console.h>
#include <board/Cst66xx.h>
#include <board/DeviceClock.h>
#include <board/EinkDisplay.h>
#include <board/GDEQ031T10Profile.h>
#include <board/EpdWire.h>
#include <board/ResetCause.h>
#include <apps/Apps.h>
#include <board/Es8311.h>
#include <config/AppSwitch.h>
#include <ui/ScreenIds.h>
#include <board/KeyboardDecoder.h>
#include <board/LoopStats.h>
#include <board/LowVoltageGuard.h>
#include <board/MemoryWatch.h>
#include <board/ModemTransport.h>
#include <board/PinMap.h>
#include <board/PowerUp.h>
#include <board/RadioChip.h>
#include <board/RadioIdentity.h>
#include <board/SdCard.h>
#include <board/SdConfigStore.h>
#include <board/EnergyLog.h>
#include <board/SdEventLog.h>
#include <board/SdMessageLog.h>
#include <board/Tca8418.h>
#include <board/TimeSync.h>
#include <config/ConfigLoader.h>
#include <drivers/A7682EDriver.h>
#include <ui/Splash.h>

#include "Esp32Bhi260Hub.h"
#include "Esp32Delay.h"
#include "Esp32GaugeWriter.h"
#include "Esp32Gpio.h"
#include "Esp32Heap.h"
#include "Esp32I2cBus.h"
#include "Esp32Memory.h"
#include "Esp32Millis.h"
#include "Esp32SdVolume.h"
#include "Esp32Sound.h"
#include "Esp32SpiPort.h"
#include "Esp32TcpListener.h"
#include "Esp32UartPort.h"
#include "Esp32UsbPort.h"
#include "Esp32WifiRadio.h"
#include "FlashAssets.h"
#include "MeshCoreRadio.h"
#include "SerialLog.h"
#include "ShippedCatalogs.h"
#include "Sleep.h"

// The loop task's stack: 16 KB, not the Arduino core's 8 KB. A call into the card's file system (VFS, FatFs with its
// long names on the stack, the SD driver over SPI) takes an estimated 2 to 3 KB of it by itself; a stack overflow
// there at the shelf's scan was seen on the device (2026-12-22, D-83), the reader's frames on the way taking 7 KB. The core makes the loop task with this
// size from internal RAM at start, of which the firmware's own data takes 49 KB of 320 KB; the "Loop:" line and
// the reader's chapter line say the room left (the high-water mark). At global scope: it replaces the core's
// weak definition.
SET_LOOP_TASK_STACK_SIZE(16 * 1024);

namespace {

// ---- what needs no configuration ----------------------------------------------------------------------------
Esp32I2cBus i2cBus;
Esp32Gpio gpio;
Esp32Delay delays;
Esp32Millis millisSource;
SerialLog serialLog;
board::DeviceClock deviceClock(millisSource);

board::Xl9555 expander(i2cBus);
board::Charger charger(i2cBus);
board::FuelGauge gauge(i2cBus);
Esp32GaugeWriter gaugeWriter;

// The card and what lives on it. Without a card the device runs on its defaults and says so; the log goes to
// the console in every case and waits in memory for the card.
Esp32SdVolume sdVolume;
board::SdCard sdCard(sdVolume, gpio, delays);
board::SdEventLog eventLog(sdCard, deviceClock, &serialLog);
board::EnergyLog energyLog(sdCard, gauge, deviceClock);
board::SdConfigStore configStore(sdCard);
board::SdMessageLog messageLog(sdCard);

board::Tca8418 keyboard(i2cBus, delays);
board::KeyboardDecoder keyboardDecoder;
board::Cst66xxTouch touch(i2cBus, delays);
board::TouchDecoder touchDecoder;
// A touch chip not found at start is asked again from the loop (issue 122, D-85).
board::TouchRecovery touchRecovery(touch, expander, delays);
board::Drv2605 hapticDriver(i2cBus);
board::BoardHaptic haptic(hapticDriver, expander, deviceClock, delays);
Esp32Bhi260Hub motionHub;
board::BoardMotion motion(expander, motionHub, delays);

// The pins are given from the processor's side: it receives on the line the modem transmits on.
Esp32UartPort modemUart(Serial1, 115200, board::pin::kModemUartRx, board::pin::kModemUartTx, 4096);  // D-41
Esp32UartPort gnssUart(Serial2, 38400, board::pin::kGnssUartRx, board::pin::kGnssUartTx);
board::ModemTransport modemTransport(modemUart, expander, gpio, delays, millisSource, eventLog);
#if PHONE_OS_APP_RECORDER
// The voice recorder's sound (D-77); the speaker's owner is the modem's transport, whose wish always wins.
board::Es8311 codec(i2cBus);
Esp32Sound sound(codec, modemTransport.speaker());
#endif
// The crash lock of an app (D-77): which app ran, kept through a restart that is not a power cut. The recorder's
// mark is its page; the reader marks itself from the start of its page to its end (apps::Services::running), so
// that the shelf's scan and the titles of new books, read before the loop's next pass, are covered.
constexpr uint32_t kRecorderOpen = 0x52454331;   // "REC1"
constexpr uint32_t kReaderOpen = 0x52454144;     // "READ" (D-83)
RTC_NOINIT_ATTR uint32_t appOpen;
// A lock that could not be written at a start (the card did not answer after the crash): tried again at the next.
RTC_NOINIT_ATTR uint32_t lockPending;
bool readerRunning = false;
board::TimeSync timeSync(deviceClock, eventLog);

// The panel, driven with the GDEQ031T10 profile (docs/hardware/device-display.md). A build without a profile says so at
// start and does not drive the panel.
Esp32SpiPort displaySpi;
// The radio chip, on the same bus with its own chip select: kept powered and asleep (D-79).
Esp32SpiPort radioSpi;
board::RadioChip radioChip(radioSpi, gpio, delays);
board::EpdWire displayWire(displaySpi, gpio, delays);
board::EinkDisplay display(displayWire, &board::gdeq031t10Profile(), millisSource, eventLog);

Esp32WifiRadio wifiRadio(eventLog);
board::BoardWifi wifi(wifiRadio);
Esp32TcpListener tcpListener;
board::BoardTcpServer tcpServer(tcpListener);
FlashAssets flashAssets;

i18n::Translator translator;
std::string firmwareVersion;

// ---- what needs the configuration: made in setup() once the card has been read ---------------------------------
std::unique_ptr<A7682EDriver> modem;
std::unique_ptr<board::BoardPower> power;
std::unique_ptr<board::BoardGnss> gnss;
std::unique_ptr<boot::Runtime> runtime;
int batteryMah = board::kDefaultBatteryMah;
bool powerOffLogged = false;
board::SwitchOff lowVoltageOff = board::SwitchOff::None;   // the switch-off was asked by the guard, not by a person
board::LowVoltageGuard lowVoltageGuard;
bool inStandby = false;               // the last pass's PowerDecision::standby, for the guard's reserve line
board::LoopStats loopStats;
board::MemoryWatch memoryWatch;   // the internal RAM the Wi-Fi driver needs (D-88)
uint32_t lastVoltageCheckMs = 0;
const char* const kBoardName = "T-Deck Pro MAX";   // on the status page and the splash picture
const char* const kProjectName = "Phone OS";   // on the splash picture; never shortened, it wraps

// ---- the radio ---------------------------------------------------------------------------------------------
std::unique_ptr<MeshCoreRadio> meshRadio;
uint32_t lastAdvertiseMs = 0;
bool advertisedWithoutTime = false;   // the clock was unknown at the last advertisement
// A node is heard as a contact only after its advertisement, and strangers write to it only then. Once at the
// start and then every ten minutes while the emergency lasts: a few bytes of the name, within the airtime limit.
constexpr uint32_t kAdvertiseEveryMs = 10UL * 60UL * 1000UL;

// The application asked for the radio. Its rail is never switched (D-79): the expander's boot state has it on, and
// the chip has slept since the start of the firmware. The Radio domain wakes it (its chip select falls, BUSY low is
// awaited), and begin() sets it up from nothing, as the cold start of that sleep leaves it: RadioLib pulls the
// reset line (GPIO 4) and waits for BUSY before every command. A chip that did not wake is tried all the same,
// because that reset brings up any chip that can work at all, and in an emergency the radio is worth the try.
// The antenna switch (leg kRadioAntenna: high is the internal antenna, the one that comes with the device, D-61)
// is high in the boot state already and is set again, so that the radio does not depend on what else wrote the
// expander; a switch that does not answer keeps the boot state.
void startRadio() {
  if (meshRadio) return;
  if (!power->setEnabled(PowerDomain::Radio, true)) eventLog.log("Radio: the chip did not wake; its reset is tried");
  if (!expander.set(board::leg::kRadioAntenna, true)) eventLog.log("Radio: the antenna switch did not answer");
  meshRadio.reset(new MeshCoreRadio(deviceClock));
  // The key pair on the card (board/RadioIdentity.h): a file the card did not give is never written over.
  const board::RadioIdentityFile stored = board::readRadioIdentity(configStore, MeshCoreRadio::kIdentityBytes);
  using Found = board::RadioIdentityFile::State;
  Found found = stored.state;
  // A key pair the adapter does not take is not one (it checks only the size, which the reading checked already).
  if (found == Found::Read && !meshRadio->setIdentity(stored.bytes)) found = Found::Damaged;
  if (!meshRadio->begin(runtime->core().profile().radioName)) {
    eventLog.log("Radio: the chip does not answer");
    meshRadio.reset();
    power->setEnabled(PowerDomain::Radio, false);   // a sleep that fails here is tried again by the power coordination
    runtime->core().radioStartFailed();
    return;
  }
  // A chip that only its reset woke is awake now: the domain is told, so that it agrees with the chip.
  power->setEnabled(PowerDomain::Radio, true);
  const std::string identity = meshRadio->identity();
  if (found == Found::Read) eventLog.log("Radio: the stored identity is used");
  else if (found == Found::Unreadable)
    eventLog.log("Radio: the stored identity could not be read; a new one is used until the next start, the file is kept");
  else if (board::storeNewRadioIdentity(configStore, found, identity))
    eventLog.log(found == Found::Damaged ? "Radio: the stored identity was damaged; a new one was made and stored"
                                         : "Radio: a new identity was made and stored");
  else eventLog.log("Radio: a new identity was made and could not be stored");
  runtime->core().setRadio(meshRadio.get());
  meshRadio->advertise();
  lastAdvertiseMs = millis();
  advertisedWithoutTime = deviceClock.epochUtc() == 0;
  eventLog.log("Radio: started");
}

// The emergency is over, or the radio was switched off by hand in the emergency mode, where it may start again
// without a restart (D-94). The application lets go first, because nothing may hold the object when it goes; the
// chip is then put to sleep through the Radio domain (SetSleep, D-79), never cut off.
void stopRadio() {
  runtime->core().setRadio(nullptr);
  if (!meshRadio) return;
  meshRadio->end();
  meshRadio.reset();
  eventLog.log(power->setEnabled(PowerDomain::Radio, false)
                   ? "Radio: stopped, the chip asleep"
                   : "Radio: stopped; the chip did not go to sleep, the power coordination tries again");
}

// What the console asks of the device.
class Host : public board::ConsoleHost {
public:
  void restart() override {
    Serial.flush();
    delay(200);
    ESP.restart();
  }
  bool sendText(const std::string& phone, const std::string& text) override { return runtime && runtime->core().send(phone, text); }
  bool handleWeb(const std::vector<uint8_t>& request, std::string& response) override {
    if (!runtime) return false;
    char head[512];
    const char* body = nullptr;
    size_t bodyLength = 0;
    const size_t headLength = runtime->web().handleRaw(request.data(), request.size(), millis() / 1000, head, sizeof(head), &body, &bodyLength);
    if (headLength == 0) return false;
    response.assign(head, headLength);
    if (bodyLength) response.append(body, bodyLength);
    return true;
  }
  std::vector<std::string> batteryReport() override {
    return board::formatBatteryDiagnostic(board::readBatteryDiagnostic(gauge, charger), batteryMah);
  }
};
Host consoleHost;
Esp32UsbPort usbPort;
board::Console console(usbPort, configStore, consoleHost, millisSource, delays);

void drainModemLog() {
  std::string line;
  while (modem && modem->pollLog(line)) eventLog.log(line);
}

void offerTimes() {
  at::NetworkTime networkTime;
  if (modem && modem->networkTime(networkTime)) timeSync.offerNetwork(networkTime.epochUtc, networkTime.tzOffsetMinutes);
  GnssFix fix;
  if (gnss && gnss->readFix(fix) && fix.valid && fix.utc) timeSync.offerSatellite(fix.utc);
  if (runtime && timeSync.source() != board::TimeSync::Source::None) runtime->core().noteTimeDelivered();
}

// One line when the retries slow down and one when the chip is found; nothing at the tries in between, so a
// chip that is really missing writes two lines a run and not one every two seconds.
void serviceTouch(uint32_t now) {
  switch (touchRecovery.service(now)) {
    case board::TouchRecovery::Event::Slower:
      eventLog.log("Touch: still not found after " + std::to_string(touchRecovery.tries()) +
                   " tries; trying every " +
                   std::to_string(board::TouchRecovery::kSlowEveryMs / 1000) + " s");
      break;
    case board::TouchRecovery::Event::Found:
      eventLog.log("Touch: CST66xx found later, after " + std::to_string(touchRecovery.tries()) + " tries, " +
                   std::to_string(touchRecovery.foundAfterMs() / 1000) + " s after the start");
      break;
    case board::TouchRecovery::Event::None: break;
  }
}

void readKeys() {
  board::KeyEvent key;
  ui::Input in;
  while (keyboard.next(key))
    if (keyboardDecoder.decode(key, in)) runtime->input(in, millis());
  board::cst66xx::Report report;
  if (touch.poll(report) && touchDecoder.decode(report, in)) runtime->input(in, millis());
}

// The power logic asked to switch off: the modem says goodbye to the network first, then the rails and the battery.
// Seen on the device 2026-10-08 (4.1.0): the picture of the page stayed after switching off (e-ink keeps it), so a
// device that was off looked on; and a switch-off the cable refuses was asked again at every pass of the loop, the
// modem shut down each time, and nobody was told. Fix host-tested where it can be (ui::drawSplash, the core's
// refusal); the order below is to be verified on the device.
void powerOff() {
  const char* const reason = board::switchOffWordKey(lowVoltageOff);
  // A cable keeps the board alive whatever the battery switch does: refuse before anything is shut down.
  if (power->externalPower()) {
    runtime->core().notePowerOffFailed();   // the notice says "only without cable", the log says why
    return;
  }
  if (!powerOffLogged) {
    powerOffLogged = true;
    eventLog.log("Power: switching off");
  }
  display.beginFrame();
  ui::drawSplash(display, kProjectName, kBoardName, "Version " + firmwareVersion,
                 runtime->translator().get(reason));
  display.endFrame();
  modem->shutdown();
  for (int i = 0; i < 200 && modem->state() != ModemState::Off; ++i) {
    modem->poll();
    drainModemLog();
    delay(50);
  }
  if (!power->powerOff()) {
    // The charger did not take the command: the modem is down, so the device starts again rather than stay on
    // without a network behind a picture that says it is off.
    eventLog.log("Power: the charger did not switch off; restarting");
    consoleHost.restart();
  }
}

// The chip's reset reason in the words of board::ResetCause (D-76).
board::ResetCause resetCause() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return board::ResetCause::PowerOn;
    case ESP_RST_SW: return board::ResetCause::Software;
    case ESP_RST_PANIC: return board::ResetCause::Crash;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return board::ResetCause::Watchdog;
    case ESP_RST_BROWNOUT: return board::ResetCause::Brownout;
    case ESP_RST_DEEPSLEEP: return board::ResetCause::Sleep;
    case ESP_RST_EXT: return board::ResetCause::External;
    default: return board::ResetCause::Unknown;
  }
}

}  // namespace

void setup() {
  // Every malloc to the PSRAM first, internal RAM only when the PSRAM is full (D-88). Arduino 2.0.17 puts every
  // block of 4096 bytes or less into internal RAM first and keeps nothing back for DMA; the language catalogs alone
  // ask for about 500 KB in such blocks, more than the internal heap of about 350 KB, so it was full and in pieces
  // before Wi-Fi started, and the Wi-Fi driver, which needs internal DMA-capable RAM for each frame it sends,
  // dropped frames without a word (2026-12-22). First, because blocks allocated before stay where they are.
  //
  // Why it is safe. Interrupts that run from IRAM with the cache off do exist (the esp_timer alarm, the USB
  // console's SOF hook, the Wi-Fi blob, the cross-core interrupt), but what they touch the SDK allocates with
  // explicit internal capabilities or statically (wifi_create_queue and esp_timer_create ask for 0x804, the Wi-Fi
  // driver's own malloc takes a preference list), never with plain malloc. Our interrupts and Arduino's are not in
  // IRAM (ARDUINO_ISR_FLAG is 0). Arduino's SPI (display, card, LoRa chip) works without DMA; the I2S and Wi-Fi
  // drivers ask for their DMA buffers with explicit capabilities. Task stacks and control blocks stay internal.
  // Two rules follow:
  // - A library that installs an ESP_INTR_FLAG_IRAM interrupt over data it got from new or malloc is unsafe from
  //   here on (RadioLib's ESP-IDF HAL, EspHal, does that; it is not built today).
  // - On the ESP32-S3 the atomic instruction (S32C1I) is not atomic on PSRAM addresses, and IDF 4.4 has no
  //   workaround (esp-idf issue 4635). Shared pointers' control blocks (WiFiClient, fs::File) land in the PSRAM
  //   now; that is safe only because the loop task alone uses them. An object shared between tasks or cores that
  //   needs read-modify-write atomics must be a global or static, or be allocated with MALLOC_CAP_INTERNAL.
  heap_caps_malloc_extmem_enable(0);
  memory::watchFailedAllocations();
  // The default transmit buffer (256 bytes) is what a long console answer runs into; a larger one lets most
  // answers go out in one piece. Must come before begin(), which only creates the default one when none exists.
  Serial.setTxBufferSize(4096);
  Serial.setRxBufferSize(4096);   // the default of 256 bytes overflowed when a computer wrote a file: the loop reads the port once in about 56 ms
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // never wait for a computer to read the console
  Wire.begin(board::pin::kI2cSda, board::pin::kI2cScl);
  Wire.setClock(100000);
  const board::PowerUpReport up = board::powerUp(expander, gpio, delays);

  // The card first: what the other parts say about themselves is then written to it.
  boardSpi();  // starts the one SPI bus before anything on it is asked
  sdCard.begin(eventLog);
  const board::ResetCause cause = resetCause();
  eventLog.log(board::resetCauseLine(cause));
  // On the card too, not only on the console: a silent expander was seen in the log only as a modem that
  // could not be switched on (issue 103).
  eventLog.log(std::string("Board: expander ") +
               (!up.expander ? "silent at two tries: modem, radio, receiver and motor stay off"
                : up.expanderTries > 1 ? "answers at the second try"
                                       : "answers") +
               (up.ok() ? ", started" : ", started with errors"));
  // The idle level of the three wake lines, with the pull-ups of board::powerUp in place: a line that idles low
  // is armed to wake on high (device/Sleep.h, D-34), and this line says which it is, on the cable too.
  eventLog.log(std::string("Wake lines: keyboard ") + (gpio.read(board::pin::kKeyboardInterrupt) ? "high" : "low") +
               ", touch " + (gpio.read(board::pin::kTouchInterrupt) ? "high" : "low") +
               ", ring " + (gpio.read(board::pin::kModemRing) ? "high" : "low"));
  configStore.recover();
  // An app that ran when the firmware crashed or hung is switched off until the parents switch it on. The reader
  // opens books from the card, files nobody here checked: one that makes it fail must not do so at every start.
  // A lock the card did not take at the last start is tried again (a power cut ends it: the parents' page is then
  // the way).
  {
    uint32_t lock = board::startedAfterFailure(cause) ? appOpen : 0;
    if (lock != kRecorderOpen && lock != kReaderOpen && cause != board::ResetCause::PowerOn) lock = lockPending;
    lockPending = 0;
    if (lock == kRecorderOpen || lock == kReaderOpen) {
      const bool reader = lock == kReaderOpen;
      if (config::applyCrashLock(configStore, reader ? "reader" : "recorder")) {
        eventLog.log(reader ? "Reader: switched off, it ran when the firmware failed; the parents switch it on again"
                            : "Recorder: switched off, its page was open when the firmware failed; the parents switch it on again");
      } else {
        lockPending = lock;
        eventLog.log(std::string(reader ? "Reader" : "Recorder") +
                     ": to be switched off after the failure, but the card did not answer; tried again at the next start");
      }
    }
  }
  appOpen = 0;
  const config::ConfigLoader::Result loaded = config::ConfigLoader(configStore).load();
  batteryMah = loaded.profile.batteryCapacityMah;

  A7682EDriver::Config modemConfig;
  modemConfig.apn = loaded.profile.modemApn;
  modemConfig.simPin = loaded.simPin;
  modem.reset(new A7682EDriver(modemTransport, modemConfig));
  power.reset(new board::BoardPower(expander, gpio, charger, gauge, *modem, radioChip));
  power->setClock(millisSource);   // one reading of the battery chips a second serves every question (D-31)
  gnss.reset(new board::BoardGnss(*power, gnssUart, deviceClock));

  power->begin((uint16_t)batteryMah, gaugeWriter, eventLog);
  eventLog.log(keyboard.begin() ? "Keyboard: answers" : "Keyboard: does not answer");
  using board::TouchRecovery;
  eventLog.log(touchRecovery.start(millis())
                   ? std::string("Touch: CST66xx found")
                   : "Touch: not found or not a CST66xx; trying again every " +
                         std::to_string(TouchRecovery::kFastEveryMs / 1000) + " s, after " +
                         std::to_string(TouchRecovery::kFastForMs / 1000) + " s every " +
                         std::to_string(TouchRecovery::kSlowEveryMs / 1000) + " s");
  motion.begin();
  modemUart.begin();
  gnssUart.begin();
  modemTransport.begin();
  display.begin();
  // The device's own picture while the rest starts, as 3.x showed it; no words, the catalogs come next.
  display.beginFrame();
  ui::drawSplash(display, kProjectName, kBoardName, "Version " + shipped::version());
  display.endFrame();

  // The catalogs are the largest user of small blocks: these two lines show where they went (D-88).
  eventLog.log("Memory: before the catalogs; " + heapSummary());
  shipped::load(translator, [](const std::string& line) { eventLog.log(line); });
  eventLog.log("Memory: after the catalogs; " + heapSummary());
  firmwareVersion = shipped::version();
  runtime.reset(new boot::Runtime(
      boot::Capabilities{deviceClock, *power, *modem, *gnss, haptic, eventLog, configStore, wifi, tcpServer, flashAssets, display,
                         [] { return (uint32_t)esp_random(); }, firmwareVersion.c_str(), nullptr, &motion, kBoardName, &messageLog,
#if PHONE_OS_APP_RECORDER
                         &sound
#else
                         nullptr
#endif
                         ,
                         // The loop's stack never used so far: FreeRTOS counts it in bytes on the ESP32.
                         [] { return (int32_t)uxTaskGetStackHighWaterMark(nullptr); },
                         [](const char* app, bool on) {
                           if (std::strcmp(app, "reader") != 0) return;
                           readerRunning = on;
                           appOpen = on ? kReaderOpen : 0;   // at once, not at the next pass
                         }},
      translator, millis()));
  // The named zone of settings.toml is in force when the time sync writes its line about a new time.
  timeSync.setZoneRule([](uint32_t epoch, int fallback) { return runtime ? runtime->core().zoneOffsetMinutes(epoch, fallback) : fallback; });
  power->setEnabled(PowerDomain::Cellular, true);
  eventLog.log("Boot: the runtime runs, firmware " + firmwareVersion);
  // The loop is watched from here on (D-76): the SDK already runs the task watchdog for the idle task of core 0;
  // this raises its time to the longest pass known and adds the loop, which then restarts the device when it hangs.
  // On ESP-IDF 4.4 a second init only changes the time and the panic. The start above is not watched: it runs once.
  esp_task_wdt_init(board::kLoopWatchdogSeconds, true);
  if (esp_task_wdt_add(nullptr) != ESP_OK) eventLog.log("Boot: the loop could not be put under the watchdog");
}

// Times a part of the loop pass for the statistics line (decisions D-20, D-25).
struct SectionTimer {
  board::LoopStats::Section id;
  uint32_t start;
  explicit SectionTimer(board::LoopStats::Section section) : id(section), start(micros()) {}
  ~SectionTimer() { loopStats.section(id, micros() - start); }
};

void loop() {
  using Section = board::LoopStats::Section;
  esp_task_wdt_reset();  // one pass, one feed: a pass that never ends restarts the device (D-76)
  {
    const uint8_t visible = runtime ? runtime->stack().visibleId() : 0;
    appOpen = !runtime ? 0 : visible == ui::screen::kRecorder ? kRecorderOpen : readerRunning ? kReaderOpen : 0;
  }
  const uint32_t now = millis();
  const uint32_t passStartUs = micros();
  {
    SectionTimer timer(Section::Console);
    sdCard.poll(now, eventLog);
    eventLog.flush();
    console.poll();
  }
  {
    SectionTimer timer(Section::Keys);
    serviceTouch(now);
    readKeys();
  }
  {
    SectionTimer timer(Section::Modem);
    modem->poll();
    drainModemLog();
    offerTimes();
    haptic.service();
  }

  {
    SectionTimer timer(Section::Housekeeping);
    // The cell is protected by the firmware (D-5): a minute below the empty line on the battery switches off, and a
    // minute in standby below the reserve line too, so that the device can be switched on once more (D-71).
    if (now - lastVoltageCheckMs >= 5000) {
      lastVoltageCheckMs = now;
      const int mv = power->batteryMillivolts();
      const bool onBattery = !power->externalPower();
      if (!onBattery) lowVoltageOff = board::SwitchOff::None;   // a switch-off the cable refused is asked again after the next discharge
      const board::SwitchOff why = lowVoltageGuard.update(now, mv, onBattery, inStandby);
      if (why != board::SwitchOff::None && lowVoltageOff == board::SwitchOff::None) {
        lowVoltageOff = why;
        eventLog.log("Battery: " + std::to_string(mv) +
                     (why == board::SwitchOff::Reserve
                          ? " mV for a minute in standby, switching off and keeping the reserve"
                          : " mV for a minute, switching off to protect the cell"));
        runtime->core().requestPowerOff();
      }
    }
  }

  PowerDecision decision;
  {
    SectionTimer timer(Section::Step);
    decision = runtime->step(now);
    inStandby = decision.standby;
  }

  {
    SectionTimer timer(Section::Housekeeping);
    // One reading of the battery every ten minutes (docs/hardware/energy-log.md). The cable is asked only when a line is due.
    if (energyLog.due(now))
      energyLog.record(now, power->externalPower() ? board::EnergyState::Cable
                            : decision.modemShouldSleep ? board::EnergyState::ModemSleep
                                                        : board::EnergyState::Awake);

    if (runtime->core().takeRadioStartRequest()) startRadio();
    if (runtime->core().takeRadioStopRequest()) stopRadio();
    if (meshRadio) {
      meshRadio->loop();
      // Signed: startRadio() above sets the time after `now` was taken, and the unsigned difference would be huge, so
      // that the first advertisement went out twice (seen on the device on 2026-12-24).
      // An advertisement without the time counts from 2020, and a node that knows this one ignores it: the first
      // one with the time follows as soon as there is one (D-92).
      const bool timeCame = advertisedWithoutTime && deviceClock.epochUtc() != 0;
      if (timeCame || static_cast<int32_t>(now - lastAdvertiseMs) >= static_cast<int32_t>(kAdvertiseEveryMs)) {
        meshRadio->advertise();
        lastAdvertiseMs = now;
        advertisedWithoutTime = deviceClock.epochUtc() == 0;
      }
    }
    if (runtime->core().powerOffRequested()) powerOff();
    if (runtime->restartRequested()) consoleHost.restart();
  }

  // The pass is timed without the sleep or the pause that ends it (decisions D-20, D-25; docs/hardware/device-console.md).
  const uint32_t workUs = micros() - passStartUs;
  uint32_t sleptMs = 0;
  // A packet the radio holds (its DIO1 is high) is read at the next pass, not after a sleep, and a packet MeshCore
  // waits to send (an ACK) leaves at its time, not at the next wake of the timer (device/Sleep.h).
  if (decision.cpuMaySleep && !haptic.busy() && decision.cpuSleepMs > 0 &&
      !(meshRadio && (radioLineHigh() || meshRadio->hasWork()))) {
    const uint32_t before = millis();
    const SleepReport report = lightSleep(decision.cpuSleepMs, meshRadio != nullptr);
    // A sleep that nothing ended did not happen: the processor went down and came up at once (a wake line already
    // at its level), which the night of 2026-10-14 counted as 23 % asleep at 105 mA. Only the timer or a line
    // ending it is sleep.
    sleptMs = report.cause == board::LoopStats::WakeCause::Other ? 0 : millis() - before;
    loopStats.sleep(report.lowBefore, report.cause);
  } else {
    delay(5);
  }
  loopStats.pass(now, workUs, sleptMs, decision.cpuMaySleep);
  if (loopStats.due(millis())) eventLog.log(loopStats.takeLine(millis(), (int32_t)uxTaskGetStackHighWaterMark(nullptr)));
  // Bytes from the modem lost in the receive queue (D-41): at most one line a minute, with the count. None is
  // expected with the larger queue; the line is what tells whether it is large enough.
  static uint32_t uartOverflows = 0;
  static uint32_t uartReportedMs = 0;
  uartOverflows += modemUart.takeOverflows();
  if (uartOverflows > 0 && millis() - uartReportedMs >= 60000) {
    eventLog.log("Modem UART: receiving failed " + std::to_string(uartOverflows) + " times, the buffer overflowed and bytes were lost");
    uartOverflows = 0;
    uartReportedMs = millis();
  }
  // The internal RAM the Wi-Fi driver sends from, and failed allocations: a line when it changes (D-88).
  if (memoryWatch.due(millis())) {
    const std::string line = memoryWatch.check(millis(), memory::reading());
    if (!line.empty()) eventLog.log(line + "; " + heapSummary());
  }
}
