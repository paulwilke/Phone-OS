// Host tests for the emergency mode (D-96): it needs no permission of the parents, opens the calls, the radio and the
// school time, spares the battery with a search every half hour, works together with the SOS, and lasts over a
// restart and a card that refuses now and then, until somebody ends it.

#include <unity.h>

#include <fstream>
#include <memory>
#include <sstream>

#include <CoreFakes.h>
#include <app/AppCore.h>
#include <boot/EmergencyModeFile.h>
#include <fakes/FakeConfigStore.h>
#include <fakes/FakeWifi.h>

using namespace people;
using Choices = EmergencyMode::Choices;

void setUp() {}
void tearDown() {}

namespace {

uint32_t fixedRandom() { return 12345678u; }

// Nothing the parents could switch on is on, and a school time runs: the mode must not need any of it.
Profile strict() { return ProfileBuilder().childName("Alex").schoolTime("tue", "14:00", "15:00").build(); }

Profile noSchool() { return ProfileBuilder().childName("Alex").build(); }

struct Device {
  FakeClock clock;
  FakePower power{&clock};
  FakeModem modem{clock};
  FakeGnss gnss{power, clock};
  FakeRadioLink radio;
  FakeHaptic haptic{clock};
  FakeEventLog log{&clock};
  FakeWifi wifi;
  i18n::Translator translator;
  AppCore core;

  explicit Device(Profile profile = strict())
      : core((init(), clock), power, modem, gnss, haptic, log, translator, std::move(profile)) {
    core.setWifi(wifi, fixedRandom);
    core.start();
  }

  void init() {
    std::ifstream in("lang/en.toml");
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    i18n::Catalog catalog;
    TEST_ASSERT_TRUE(!text.empty() && catalog.parse(text.data(), text.size()));
    translator.add(catalog);
    clock.setTzOffsetMinutes(coretest::kZoneMinutes);
    clock.advanceSeconds(100);
    clock.setEpochUtc(coretest::kTuesdayAfternoon);
    power.setEnabled(PowerDomain::Cellular, true);
    modem.begin();
    modem.setNetwork("Example Mobile", 4);
    gnss.fixAfter(2, 48.1, 11.5, 1.5);
  }

  void run(uint32_t seconds) {
    for (uint32_t i = 0; i < seconds; ++i) {
      clock.advanceSeconds(1);
      core.poll(false, 10000);
      host();
    }
  }
  // What device/main.cpp does with the application's requests.
  void host() {
    if (core.takeRadioStartRequest()) {
      if (radioWorks) {
        radio.setUp(true);
        core.setRadio(&radio);
        ++radioStarts;
      } else {
        core.radioStartFailed();
      }
    }
    if (core.takeRadioStopRequest()) {
      core.setRadio(nullptr);
      radio.setUp(false);
    }
  }
  void noNetwork() { modem.setNetwork("", 0); }
  void network() { modem.setNetwork("Example Mobile", 4); }
  bool cellular() { return power.isEnabled(PowerDomain::Cellular); }
  AppCore::State::EmergencyModeState mode() { return core.state().emergencyMode; }
  void sos() {
    TEST_ASSERT_TRUE(core.beginSos());
    TEST_ASSERT_TRUE(core.chooseSos(SosPing::Kind::Emergency));
  }
  // Seconds until the modem is on (or off), at most `limit`.
  uint32_t secondsUntilCellular(bool on, uint32_t limit) {
    uint32_t seconds = 0;
    while (cellular() != on && seconds < limit) {
      run(1);
      ++seconds;
    }
    return seconds;
  }

  // The modem as it is on the device: the power domain is the modem itself, which takes its time to switch off and to
  // send a text.
  void slowModem(uint32_t shutdownSeconds, uint32_t sendSeconds) {
    power.drive(modem);
    modem.takeTimeToShutDown(shutdownSeconds);
    modem.takeTimeToSend(sendSeconds);
  }

  bool radioWorks = true;
  int radioStarts = 0;
};

// The same with the card behind it, as the Runtime wires them.
struct Kept {
  Device d;
  boot::EmergencyModeFile file;
  explicit Kept(FakeConfigStore& store) : file(store, d.core) {}
  void run(uint32_t seconds) {
    for (uint32_t i = 0; i < seconds; ++i) {
      file.poll(static_cast<uint32_t>(d.clock.uptimeMillis()));
      d.run(1);
    }
  }
};

std::string kept(FakeConfigStore& store) {
  std::string words;
  store.read(boot::EmergencyModeFile::kPath, words, 200);
  return words;
}

FakeConfigStore card() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "");
  return store;
}

}  // namespace

// ---- what it opens -------------------------------------------------------------------------------------------------

void test_everybody_may_be_called_in_the_mode_and_in_school_time() {
  Device d;
  TEST_ASSERT_TRUE(d.core.state().schoolTime);
  TEST_ASSERT_FALSE(d.core.dial(kStranger));
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.mode().on);
  TEST_ASSERT_FALSE(d.core.state().schoolTime);
  TEST_ASSERT_TRUE(d.core.dial(kStranger));
  TEST_ASSERT_TRUE(d.modem.state() == ModemState::Dialing);
}

void test_everybody_may_call_the_device_in_the_mode() {
  Device d;
  d.core.startEmergencyMode();
  d.modem.injectIncomingCall(kStranger);
  d.run(1);
  TEST_ASSERT_TRUE(d.core.callState() == ModemState::RingingIn);
  TEST_ASSERT_TRUE(d.core.answer());
  TEST_ASSERT_TRUE(d.modem.state() == ModemState::InCall);
}

void test_an_sms_of_a_stranger_arrives_in_the_mode_only() {
  Device d;
  d.modem.injectSms(kStranger, "before", 1);
  d.run(1);
  TEST_ASSERT_EQUAL(0, d.core.state().unread);
  d.core.startEmergencyMode();
  d.modem.injectSms(kStranger, "hello", 2);
  d.modem.injectSms("Provider", "Your balance", 3);          // a name is no number; it may come, like a hidden caller
  d.run(1);
  TEST_ASSERT_EQUAL(2, d.core.state().unread);
  TEST_ASSERT_EQUAL_STRING(kStranger, d.core.history().at(0).peer);
  TEST_ASSERT_EQUAL_STRING("hello", d.core.history().at(0).text);
  d.core.endEmergencyMode();
  d.modem.injectSms(kStranger, "after", 4);
  d.run(1);
  TEST_ASSERT_EQUAL(2, d.core.state().unread);               // what came stays, nothing new comes
}

void test_a_position_query_of_a_stranger_is_only_a_text_in_the_mode() {
  Device d;
  d.core.startEmergencyMode();
  const std::string trigger = d.translator.getIn("en", "sms.command.where");
  TEST_ASSERT_EQUAL_STRING("#WhereAreYou", trigger.c_str());
  d.modem.injectSms(kStranger, trigger, 1);
  d.run(120);
  TEST_ASSERT_EQUAL(1, d.core.history().count());
  TEST_ASSERT_EQUAL_STRING(trigger.c_str(), d.core.history().at(0).text);
  TEST_ASSERT_TRUE(d.modem.sent().empty());                  // no position leaves
}

void test_an_sms_may_be_written_to_every_number_in_the_mode_only() {
  Device d;
  TEST_ASSERT_FALSE(d.core.write(kStranger, "we are safe"));
  TEST_ASSERT_TRUE(d.core.state().notice.kind == NoticeKind::CallNotAllowed);
  TEST_ASSERT_TRUE(d.core.write(kParentOne, "we are safe"));
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.core.write(kStranger, "we are safe"));
  TEST_ASSERT_FALSE(d.core.write("Provider", "stop"));       // no phone number, as for a call
  d.core.endEmergencyMode();
  TEST_ASSERT_FALSE(d.core.write(kStranger, "and now?"));
  d.run(1);
  TEST_ASSERT_EQUAL(2, d.modem.sent().size());
  TEST_ASSERT_EQUAL_STRING(kStranger, d.modem.sent()[1].phone.c_str());
}

// Accepted while it was allowed: it is a promise, and the end of the mode, which switches the modem on, is when it leaves.
void test_an_sms_to_a_stranger_that_waits_when_the_mode_ends_still_leaves() {
  Device d;
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.core.write(kStranger, "we are safe"));
  TEST_ASSERT_EQUAL(1, d.core.state().queued);
  d.secondsUntilCellular(false, 600);
  TEST_ASSERT_TRUE(d.core.endEmergencyMode());
  d.run(5);
  TEST_ASSERT_EQUAL(1, d.core.state().queued);
  TEST_ASSERT_FALSE(d.core.write(kStranger, "a second one"));
  d.network();
  d.run(5);
  TEST_ASSERT_EQUAL(0, d.core.state().queued);
  TEST_ASSERT_EQUAL(1, d.modem.sent().size());
  TEST_ASSERT_EQUAL_STRING(kStranger, d.modem.sent()[0].phone.c_str());
  TEST_ASSERT_TRUE(d.radio.sent().empty());                  // an SMS stays an SMS (D-93)
}

void test_the_radio_runs_in_the_mode_although_the_parents_did_not_allow_it() {
  Device d;
  TEST_ASSERT_FALSE(d.core.requestRadioStart());
  d.core.startEmergencyMode();
  TEST_ASSERT_FALSE(d.mode().radio);                       // it spares the battery: nobody asked for it yet
  TEST_ASSERT_TRUE(d.core.requestRadioStart());
  d.run(1);
  TEST_ASSERT_TRUE(d.core.state().radioAttached);
  d.radio.addPeer("Node One", true, 0);
  TEST_ASSERT_TRUE(d.core.sendRadio("Node One", "is anybody there"));
  d.radio.deliver("Node Two", "yes", 0);
  d.run(1);
  TEST_ASSERT_EQUAL(1, d.core.state().unread);
  TEST_ASSERT_EQUAL(0, d.modem.sent().size());             // a radio message stays a radio message (D-93)
}

void test_the_radio_can_be_switched_off_and_on_again_without_a_restart() {
  Device d;
  d.core.startEmergencyMode();
  for (int round = 1; round <= 3; ++round) {
    TEST_ASSERT_TRUE(d.core.requestRadioStart());
    d.run(1);
    TEST_ASSERT_TRUE(d.core.state().radioAttached);
    TEST_ASSERT_TRUE(d.core.switchRadioOff());
    d.run(1);
    TEST_ASSERT_FALSE(d.core.state().radioAttached);
    TEST_ASSERT_EQUAL(round, d.radioStarts);
  }
  TEST_ASSERT_FALSE(d.core.restartRequested());
}

void test_a_radio_that_does_not_start_is_told_and_can_be_tried_again() {
  Device d;
  d.radioWorks = false;
  d.core.startEmergencyMode();
  d.core.requestRadioStart();
  d.run(1);
  TEST_ASSERT_TRUE(d.mode().radioFailed);
  TEST_ASSERT_FALSE(d.mode().radio);
  TEST_ASSERT_TRUE(d.mode().on);
  d.radioWorks = true;
  d.core.requestRadioStart();
  d.run(1);
  TEST_ASSERT_FALSE(d.mode().radioFailed);
  TEST_ASSERT_TRUE(d.core.state().radioAttached);
}

// ---- the search for a network --------------------------------------------------------------------------------------

void test_with_a_network_the_modem_stays_on() {
  Device d;
  d.core.startEmergencyMode();
  d.run(3 * 3600);
  TEST_ASSERT_TRUE(d.cellular());
  TEST_ASSERT_TRUE(d.core.state().registered);
}

void test_without_a_network_it_searches_at_once_and_then_every_half_hour() {
  Device d;
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.cellular());
  TEST_ASSERT_UINT32_WITHIN(2, Connectivity::kSaveSearchWindowSeconds, d.secondsUntilCellular(false, 600));
  for (int day = 0; day < 5; ++day) {
    TEST_ASSERT_UINT32_WITHIN(2, 30 * 60, d.secondsUntilCellular(true, 7200));
    TEST_ASSERT_UINT32_WITHIN(2, Connectivity::kSaveSearchWindowSeconds, d.secondsUntilCellular(false, 600));
  }
  TEST_ASSERT_TRUE(d.mode().on);
}

void test_the_parents_interval_counts_where_they_set_one() {
  Device d(ProfileBuilder().radioCellularRetry(5).build());
  TEST_ASSERT_EQUAL_UINT32(0, d.mode().searchMinutes);
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  TEST_ASSERT_EQUAL_UINT32(5, d.mode().searchMinutes);
  d.secondsUntilCellular(false, 600);
  TEST_ASSERT_UINT32_WITHIN(2, 5 * 60, d.secondsUntilCellular(true, 7200));
}

void test_the_automatic_search_can_be_switched_off_and_a_search_by_hand_still_goes() {
  Device d;
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.mode().search);
  TEST_ASSERT_TRUE(d.core.setEmergencySearch(false));
  d.secondsUntilCellular(false, 600);
  TEST_ASSERT_EQUAL_UINT32(6 * 3600, d.secondsUntilCellular(true, 6 * 3600));
  TEST_ASSERT_TRUE(d.core.setCellularEnabled(true));
  TEST_ASSERT_TRUE(d.cellular());
  d.network();
  d.run(600);
  TEST_ASSERT_TRUE(d.cellular());                          // found: it stays
}

void test_a_network_that_comes_back_is_found_and_brings_the_waiting_message() {
  Device d;
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  d.secondsUntilCellular(false, 600);
  d.network();
  d.modem.injectSms(kParentOne, "we are at home", 1);
  d.secondsUntilCellular(true, 7200);
  d.run(5);
  TEST_ASSERT_TRUE(d.core.state().registered);
  TEST_ASSERT_EQUAL(1, d.core.state().unread);
}

void test_a_modem_switched_off_by_hand_comes_back_for_a_visit_only() {
  Device d;
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.core.setCellularEnabled(false));
  TEST_ASSERT_FALSE(d.cellular());
  TEST_ASSERT_UINT32_WITHIN(2, 30 * 60, d.secondsUntilCellular(true, 7200));
  TEST_ASSERT_UINT32_WITHIN(3, Connectivity::kVisitSeconds, d.secondsUntilCellular(false, 600));
  // Switched on by hand it stays.
  TEST_ASSERT_TRUE(d.core.setCellularEnabled(true));
  d.run(600);
  TEST_ASSERT_TRUE(d.cellular());
}

void test_a_visit_is_not_ended_during_a_call() {
  Device d;
  d.core.startEmergencyMode();
  d.core.setCellularEnabled(false);
  d.secondsUntilCellular(true, 7200);
  d.run(5);
  d.modem.injectIncomingCall(kStranger);
  d.run(1);
  TEST_ASSERT_TRUE(d.core.answer());
  d.run(900);
  TEST_ASSERT_TRUE(d.modem.state() == ModemState::InCall);
  d.modem.remoteHangup();
  TEST_ASSERT_LESS_OR_EQUAL_UINT32(3, d.secondsUntilCellular(false, 600));
}

// ---- the receiver and Wi-Fi ----------------------------------------------------------------------------------------

void test_the_receiver_runs_while_it_is_switched_on_in_the_mode() {
  Device d;
  d.run(600);                                              // the fix of the start is over
  d.core.startEmergencyMode();
  d.run(5);
  TEST_ASSERT_FALSE(d.core.state().positioningActive);
  TEST_ASSERT_TRUE(d.core.setEmergencyGps(true));
  d.run(1800);
  TEST_ASSERT_TRUE(d.core.state().positioningActive);
  TEST_ASSERT_TRUE(d.core.setEmergencyGps(false));
  d.run(5);
  TEST_ASSERT_FALSE(d.core.state().positioningActive);
}

void test_wifi_is_switched_off_at_the_beginning_and_may_be_switched_on_again() {
  Device d;
  TEST_ASSERT_TRUE(d.core.setWifiMode(WifiMode::AccessPoint));
  d.run(2);
  d.core.startEmergencyMode();
  d.run(2);
  TEST_ASSERT_TRUE(d.core.state().wifiPhase == WifiPhase::Off);
  TEST_ASSERT_TRUE(d.core.setWifiMode(WifiMode::AccessPoint));
}

// ---- the end -------------------------------------------------------------------------------------------------------

void test_the_end_puts_the_parents_rules_back() {
  Device d;
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  d.core.requestRadioStart();
  d.core.setEmergencyGps(true);
  d.run(300);
  TEST_ASSERT_FALSE(d.cellular());
  TEST_ASSERT_TRUE(d.core.endEmergencyMode());
  d.network();
  d.run(2);
  TEST_ASSERT_FALSE(d.mode().on);
  TEST_ASSERT_TRUE(d.cellular());
  TEST_ASSERT_FALSE(d.core.state().radioAttached);
  TEST_ASSERT_FALSE(d.core.state().positioningActive);
  TEST_ASSERT_TRUE(d.core.state().schoolTime);
  TEST_ASSERT_FALSE(d.core.requestRadioStart());
  TEST_ASSERT_FALSE(d.core.dial(kStranger));
  d.modem.injectIncomingCall(kStranger);
  d.run(1);
  TEST_ASSERT_TRUE(d.modem.state() == ModemState::Ready);  // hung up at once
  TEST_ASSERT_FALSE(d.core.endEmergencyMode());
}

void test_it_never_ends_by_itself() {
  Device d;
  d.noNetwork();
  d.core.startEmergencyMode();
  d.core.requestRadioStart();
  d.run(2 * 24 * 3600);
  TEST_ASSERT_TRUE(d.mode().on);
  TEST_ASSERT_TRUE(d.core.state().radioAttached);
}

// ---- with the SOS --------------------------------------------------------------------------------------------------

void test_the_sos_works_in_the_mode_and_its_text_leaves_with_the_next_network() {
  Device d;
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  d.core.setEmergencySearch(false);
  d.core.setCellularEnabled(false);
  d.sos();
  d.run(1);
  TEST_ASSERT_TRUE(d.cellular());                          // it searches at once
  TEST_ASSERT_TRUE(d.mode().search);                       // and goes on searching
  TEST_ASSERT_FALSE(d.core.state().radioAttached);         // as without the mode: the parents did not allow it to the SOS
  d.run(400);
  TEST_ASSERT_EQUAL(0, d.modem.sent().size());
  TEST_ASSERT_TRUE(d.cellular());                          // as long as the text waits
  d.network();
  d.run(5);
  TEST_ASSERT_TRUE(d.modem.sent().size() >= 1);
  TEST_ASSERT_EQUAL_STRING(kParentOne, d.modem.sent()[0].phone.c_str());
}

void test_an_sos_with_a_network_leaves_the_radio_as_it_is() {
  Device d;
  d.core.startEmergencyMode();
  d.sos();
  d.run(400);
  TEST_ASSERT_FALSE(d.core.state().radioAttached);
  TEST_ASSERT_TRUE(d.modem.sent().size() >= 1);
}

Profile radioAllowed() { return ProfileBuilder().childName("Alex").radio(true).build(); }

void test_an_sos_without_a_network_begins_and_ends_its_radio_emergency_in_the_mode() {
  Device d(radioAllowed());
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  d.sos();
  d.run(1);
  TEST_ASSERT_TRUE(d.core.state().emergencyRadio);
  TEST_ASSERT_TRUE(d.core.state().radioAttached);
  TEST_ASSERT_FALSE(d.core.switchRadioOff());              // "End SOS" is the way, as without the mode
  TEST_ASSERT_TRUE(d.core.endSos());
  d.run(1);
  TEST_ASSERT_FALSE(d.core.state().radioAttached);
  TEST_ASSERT_TRUE(d.mode().on);
  d.run(200);
  TEST_ASSERT_TRUE(d.cellular());                          // the text of the SOS still waits, and leaves at once
  TEST_ASSERT_EQUAL(0, d.modem.sent().size());
  d.network();
  d.run(5);
  TEST_ASSERT_TRUE(d.modem.sent().size() >= 1);
  d.noNetwork();
  d.run(100);
  TEST_ASSERT_FALSE(d.cellular());
  TEST_ASSERT_TRUE(d.secondsUntilCellular(true, 31 * 60) < 31 * 60);   // the mode's search goes on
}

void test_a_radio_switched_on_in_the_mode_runs_on_when_an_sos_is_ended() {
  Device d(radioAllowed());
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.core.requestRadioStart());
  d.run(1);
  d.sos();
  d.run(1);
  TEST_ASSERT_TRUE(d.core.endSos());
  d.run(5);
  TEST_ASSERT_TRUE(d.core.state().radioAttached);
  TEST_ASSERT_EQUAL(1, d.radioStarts);
  TEST_ASSERT_TRUE(d.core.switchRadioOff());
  d.run(1);
  TEST_ASSERT_FALSE(d.core.state().radioAttached);
}

void test_the_radio_emergency_of_an_sos_outlasts_the_mode() {
  Device d(radioAllowed());
  d.noNetwork();
  d.run(1);
  d.sos();
  d.run(1);
  d.core.startEmergencyMode();
  d.run(5);
  TEST_ASSERT_TRUE(d.core.state().emergencyRadio);
  TEST_ASSERT_EQUAL(1, d.radioStarts);                     // it ran on, no second start
  d.core.endEmergencyMode();
  d.run(2);
  TEST_ASSERT_TRUE(d.core.state().emergencyRadio);
  TEST_ASSERT_TRUE(d.core.state().radioAttached);
  TEST_ASSERT_FALSE(d.core.setWifiMode(WifiMode::Station));   // save mode is the SOS's own again
  TEST_ASSERT_TRUE(d.core.endSos());
  d.run(2);
  TEST_ASSERT_FALSE(d.core.state().radioAttached);
  TEST_ASSERT_TRUE(d.cellular());
}

// ---- a modem that takes its time -----------------------------------------------------------------------------------

struct SosCase {
  const char* what;
  uint32_t withoutNetwork;   // seconds in the mode before the SOS, without a network; 0: with one
  bool byHandOff;            // the modem and the automatic search are switched off by hand
  uint32_t lostAfter;        // the network goes this long after the SOS (0: it is not touched)
  uint32_t backAfter;        // and is there this long after the SOS
  uint32_t slack;            // what a modem still switching off may cost
};
constexpr uint32_t kShutdownSeconds = 20;

uint32_t secondsUntilTheSosTextLeaves(const SosCase& c, bool inTheMode) {
  Device d(noSchool());                                    // the five taps are only asked for without the mode
  d.slowModem(kShutdownSeconds, 6);
  d.run(600);                                              // the fix of the start is over
  if (inTheMode) d.core.startEmergencyMode();
  if (inTheMode && c.byHandOff) {
    d.core.setEmergencySearch(false);
    d.core.setCellularEnabled(false);
  }
  if (c.withoutNetwork) d.noNetwork();
  d.run(c.withoutNetwork ? c.withoutNetwork : 1);
  d.sos();
  for (uint32_t t = 1; t < 3 * 3600; ++t) {
    if (t == c.lostAfter) d.noNetwork();
    if (t == c.backAfter) d.network();
    d.run(1);
    if (!d.modem.sent().empty()) return t;
  }
  return 3 * 3600;
}

void test_the_text_of_an_sos_leaves_as_early_in_the_mode_as_without_it() {
  const SosCase cases[] = {
      {"with a network", 0, false, 0, 0, 0},
      {"off between two searches, back soon", 600, false, 0, 95, 0},
      {"off between two searches, back later", 600, false, 0, 240, 0},
      {"off between two searches, back after an hour", 600, false, 0, 3600, 0},
      {"at the end of a search", 85, false, 0, 30, 0},
      {"lost right after the SOS", 0, false, 1, 200, 0},
      {"while the modem switches off", 95, false, 0, 1, kShutdownSeconds},
      {"while the modem switches off, back later", 95, false, 0, 300, 0},
      {"switched off by hand", 600, true, 0, 95, 0},
  };
  for (const SosCase& c : cases) {
    const uint32_t without = secondsUntilTheSosTextLeaves(c, false);
    const uint32_t with = secondsUntilTheSosTextLeaves(c, true);
    TEST_ASSERT_TRUE_MESSAGE(without < c.backAfter + 200, c.what);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32_MESSAGE(without + c.slack, with, c.what);
  }
}

void test_an_sos_while_the_modem_switches_off_gets_a_whole_search() {
  Device d;
  d.slowModem(60, 6);
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  d.run(Connectivity::kSaveSearchWindowSeconds + 5);
  TEST_ASSERT_TRUE(d.cellular());                          // still on its way off
  TEST_ASSERT_FALSE(d.core.state().cellularEnabled);
  d.sos();
  d.run(1);
  TEST_ASSERT_TRUE(d.core.state().cellularEnabled);        // wanted again
  d.run(300);
  TEST_ASSERT_TRUE(d.modem.state() == ModemState::Registering);
}

void test_ending_the_mode_while_the_modem_switches_off_leaves_it_on() {
  Device d;
  d.slowModem(60, 6);
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  d.run(Connectivity::kSaveSearchWindowSeconds + 5);
  TEST_ASSERT_FALSE(d.core.state().cellularEnabled);
  TEST_ASSERT_TRUE(d.core.endEmergencyMode());
  d.network();
  d.run(120);
  TEST_ASSERT_TRUE(d.core.state().cellularEnabled);
  TEST_ASSERT_TRUE(d.modem.state() == ModemState::Ready);
}

void test_the_search_after_a_slow_switching_off_lasts_as_long_as_any() {
  Device d;
  d.slowModem(60, 6);
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.core.setCellularEnabled(false));
  d.run(5);
  TEST_ASSERT_TRUE(d.core.setCellularEnabled(true));       // while it is still switching off
  d.run(55 + Connectivity::kSaveSearchWindowSeconds - 5);
  TEST_ASSERT_TRUE(d.core.state().cellularEnabled);
  d.run(15);
  TEST_ASSERT_FALSE(d.core.state().cellularEnabled);
}

void test_a_text_that_is_being_sent_is_not_cut_off_by_the_end_of_a_visit() {
  Device d;
  d.slowModem(5, 30);
  d.core.startEmergencyMode();
  d.core.setCellularEnabled(false);
  d.run(10);
  TEST_ASSERT_TRUE(d.secondsUntilCellular(true, 31 * 60) < 31 * 60);
  d.run(Connectivity::kVisitSeconds - 3);
  TEST_ASSERT_TRUE(d.core.send(kParentOne, "we are safe"));
  d.run(15);
  TEST_ASSERT_TRUE(d.core.state().cellularEnabled);        // the visit is over, the text is on its way
  TEST_ASSERT_EQUAL(0, d.modem.sent().size());
  d.run(30);
  TEST_ASSERT_EQUAL(1, d.modem.sent().size());
  TEST_ASSERT_FALSE(d.log.contains("modem switched off"));
  TEST_ASSERT_FALSE(d.core.state().cellularEnabled);

  // The answer to a parent's query without a fix is ready after 120 seconds only, when the visit is over.
  d.gnss.never();
  TEST_ASSERT_TRUE(d.secondsUntilCellular(true, 31 * 60) < 31 * 60);
  d.run(5);
  d.modem.injectSms(kParentOne, d.translator.getIn("en", "sms.command.where"), 1);
  d.run(200);
  TEST_ASSERT_EQUAL(2, d.modem.sent().size());
  TEST_ASSERT_FALSE(d.log.contains("modem switched off"));
  TEST_ASSERT_FALSE(d.core.state().cellularEnabled);
}

void test_the_modem_searches_on_after_an_sos_as_long_as_its_text_waits_and_then_spares_the_battery() {
  Device d;
  d.slowModem(5, 6);
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  d.sos();
  d.run(3600);
  TEST_ASSERT_TRUE(d.cellular());
  TEST_ASSERT_TRUE(d.core.setCellularEnabled(false));      // somebody at the device may still decide otherwise
  d.run(60);
  TEST_ASSERT_FALSE(d.cellular());
  TEST_ASSERT_TRUE(d.core.setCellularEnabled(true));
  d.network();
  d.run(60);
  TEST_ASSERT_TRUE(d.modem.sent().size() >= 1);
  d.noNetwork();
  d.run(Connectivity::kSaveSearchWindowSeconds + 60);
  TEST_ASSERT_FALSE(d.cellular());
}

// The beginning of an SOS is its own, not that of an earlier one whose text still waits.
void test_a_second_sos_switches_the_modem_on_while_the_text_of_the_first_waits() {
  Device d;
  d.slowModem(5, 6);
  d.noNetwork();
  d.run(1);
  d.core.startEmergencyMode();
  d.sos();
  d.run(300);
  TEST_ASSERT_TRUE(d.core.setCellularEnabled(false));
  TEST_ASSERT_TRUE(d.core.setEmergencySearch(false));
  d.run(300);
  TEST_ASSERT_FALSE(d.cellular());
  TEST_ASSERT_EQUAL(1, d.core.state().queued);
  d.sos();
  d.run(5);
  TEST_ASSERT_TRUE(d.cellular());
  TEST_ASSERT_TRUE(d.mode().search);
  TEST_ASSERT_EQUAL_STRING("on\n", d.core.emergencyModeWords().c_str());
  d.network();
  d.run(200);
  TEST_ASSERT_EQUAL(2, d.modem.sent().size());             // both have left
}

void test_an_sos_contact_that_cannot_be_dialled_neither_waits_nor_keeps_the_modem_on() {
  Profile typo = noSchool();
  typo.sosContacts = {kParentOne, "+49 17O 2222222"};      // a letter O
  Device d(typo);
  d.slowModem(5, 6);
  d.core.startEmergencyMode();
  d.sos();
  d.run(200);
  TEST_ASSERT_EQUAL(1, d.modem.sent().size());
  TEST_ASSERT_EQUAL(0, d.core.state().queued);
  TEST_ASSERT_TRUE(d.log.contains("SOS text not taken for"));
  d.noNetwork();
  d.run(Connectivity::kSaveSearchWindowSeconds + 30);
  TEST_ASSERT_FALSE(d.cellular());
}

// The modem keeps what it has taken over a restart of its own and cannot send it without a network. A text of an SOS is
// worth the battery, any other one is not.
void test_a_text_the_modem_cannot_send_keeps_it_on_for_a_while_and_that_of_an_sos_until_it_has_left() {
  Device d;
  d.slowModem(5, 60);
  d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(d.core.send(kParentOne, "we are safe"));
  d.run(1);
  d.noNetwork();
  d.run(Connectivity::kSaveSearchWindowSeconds + 60);
  TEST_ASSERT_TRUE(d.cellular());
  d.run(Connectivity::kSendingSeconds);
  TEST_ASSERT_FALSE(d.cellular());

  Device s;
  s.slowModem(5, 60);
  s.core.startEmergencyMode();
  s.sos();
  for (int i = 0; i < 300 && !s.modem.sending(); ++i) s.run(1);
  TEST_ASSERT_TRUE(s.modem.sending());
  s.noNetwork();
  s.run(3600);
  TEST_ASSERT_TRUE(s.cellular());
  s.network();
  s.run(5);
  TEST_ASSERT_EQUAL(1, s.modem.sent().size());
}

// ---- kept over a restart -------------------------------------------------------------------------------------------

void test_the_choices_are_words_and_come_back_from_them() {
  Choices all;
  all.on = all.radio = all.modemOff = all.gps = true;
  all.search = false;
  TEST_ASSERT_EQUAL_STRING("on radio modem-off no-search gps\n", EmergencyMode::encode(all).c_str());
  const Choices back = EmergencyMode::decode(EmergencyMode::encode(all));
  TEST_ASSERT_TRUE(back.on && back.radio && back.modemOff && back.gps && !back.search);
  TEST_ASSERT_EQUAL_STRING("off\n", EmergencyMode::encode(Choices()).c_str());
  TEST_ASSERT_FALSE(EmergencyMode::decode("off\n").on);
  TEST_ASSERT_FALSE(EmergencyMode::decode("").on);
  TEST_ASSERT_TRUE(EmergencyMode::decode("  on\r\nsomething-newer ").on);
  TEST_ASSERT_TRUE(EmergencyMode::decode("on").search);
}

void test_it_lasts_over_a_restart_with_what_was_chosen() {
  FakeConfigStore store = card();
  {
    Kept before(store);
    before.run(1);
    TEST_ASSERT_EQUAL_STRING("", kept(store).c_str());     // a device that never used it has no file
    before.d.core.startEmergencyMode();
    before.d.core.requestRadioStart();
    before.d.core.setEmergencyGps(true);
    before.run(2);
    TEST_ASSERT_EQUAL_STRING("on radio gps\n", kept(store).c_str());
  }
  Kept after(store);
  after.run(2);
  TEST_ASSERT_TRUE(after.d.mode().on);
  TEST_ASSERT_TRUE(after.d.core.state().radioAttached);
  TEST_ASSERT_TRUE(after.d.core.state().positioningActive);
  TEST_ASSERT_TRUE(after.d.core.dial(kStranger));
  after.d.core.hangup();
  after.d.core.endEmergencyMode();
  after.run(1);
  TEST_ASSERT_EQUAL_STRING("off\n", kept(store).c_str());
  Kept later(store);
  later.run(60);
  TEST_ASSERT_FALSE(later.d.mode().on);
}

void test_a_modem_switched_off_by_hand_stays_off_after_a_restart_but_for_the_visits() {
  FakeConfigStore store = card();
  store.put(boot::EmergencyModeFile::kPath, "on modem-off\n");
  Kept k(store);
  k.run(Connectivity::kVisitSeconds + 10);                 // the first visit is at the start
  TEST_ASSERT_FALSE(k.d.cellular());
  TEST_ASSERT_UINT32_WITHIN(15, 30 * 60, k.d.secondsUntilCellular(true, 7200));
}

void test_a_card_that_refuses_the_file_is_asked_again() {
  FakeConfigStore store = card();
  store.put(boot::EmergencyModeFile::kPath, "on\n");
  store.refuseReads(boot::EmergencyModeFile::kPath);
  Kept k(store);
  k.run(100);
  TEST_ASSERT_FALSE(k.d.mode().on);
  TEST_ASSERT_TRUE(k.d.log.contains("its file cannot be read, trying again"));
  store.refuseReads("");
  k.run(11);
  TEST_ASSERT_TRUE(k.d.mode().on);
  TEST_ASSERT_EQUAL_STRING("on\n", kept(store).c_str());   // and it was never written over
}

void test_a_listing_that_leaves_the_file_out_once_does_not_lose_the_mode() {
  for (const bool empty : {false, true}) {
    FakeConfigStore store = card();
    store.put(boot::EmergencyModeFile::kPath, "on\n");
    store.refuseReads(boot::EmergencyModeFile::kPath);
    if (empty) store.shortNextLists(1);
    else store.hideFromNextList(boot::EmergencyModeFile::kPath + 1);
    Kept k(store);
    k.run(5);
    store.refuseReads("");
    k.run(10);
    TEST_ASSERT_TRUE(k.d.mode().on);
  }
}

void test_a_write_the_card_refuses_is_tried_again() {
  FakeConfigStore store = card();
  Kept k(store);
  k.run(1);
  store.failAllWrites(true);
  k.d.core.startEmergencyMode();
  k.run(60);
  TEST_ASSERT_TRUE(k.d.mode().on);
  TEST_ASSERT_EQUAL_STRING("", kept(store).c_str());
  store.failAllWrites(false);
  k.run(11);
  TEST_ASSERT_EQUAL_STRING("on\n", kept(store).c_str());
}

void test_what_is_done_at_the_device_counts_more_than_a_file_not_read_yet() {
  FakeConfigStore store = card();
  store.put(boot::EmergencyModeFile::kPath, "on\n");
  store.refuseReads(boot::EmergencyModeFile::kPath);
  Kept k(store);
  k.run(5);
  k.d.core.startEmergencyMode();
  k.d.core.endEmergencyMode();
  k.run(1);
  store.refuseReads("");
  k.run(60);
  TEST_ASSERT_FALSE(k.d.mode().on);
  TEST_ASSERT_EQUAL_STRING("off\n", kept(store).c_str());
}

void test_a_modem_that_is_slow_to_switch_off_is_kept_as_switched_off() {
  FakeConfigStore store = card();
  Kept k(store);
  k.d.slowModem(60, 6);
  k.run(1);
  k.d.core.startEmergencyMode();
  TEST_ASSERT_TRUE(k.d.core.setCellularEnabled(false));
  k.run(2);
  TEST_ASSERT_TRUE(k.d.cellular());                        // on its way off
  TEST_ASSERT_FALSE(k.d.core.state().cellularEnabled);
  TEST_ASSERT_EQUAL_STRING("on modem-off\n", kept(store).c_str());
}

void test_a_file_read_during_an_sos_does_not_switch_the_modem_off_for_it() {
  Device d(noSchool());
  d.noNetwork();
  d.run(1);
  d.sos();
  d.run(1);
  d.core.restoreEmergencyMode("on modem-off no-search\n");
  TEST_ASSERT_TRUE(d.mode().on);
  TEST_ASSERT_TRUE(d.mode().search);
  TEST_ASSERT_TRUE(d.core.takeUnsavedEmergencyMode());     // and the card is told
  TEST_ASSERT_EQUAL_STRING("on\n", d.core.emergencyModeWords().c_str());
  d.run(600);
  TEST_ASSERT_TRUE(d.cellular());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_everybody_may_be_called_in_the_mode_and_in_school_time);
  RUN_TEST(test_everybody_may_call_the_device_in_the_mode);
  RUN_TEST(test_an_sms_of_a_stranger_arrives_in_the_mode_only);
  RUN_TEST(test_a_position_query_of_a_stranger_is_only_a_text_in_the_mode);
  RUN_TEST(test_an_sms_may_be_written_to_every_number_in_the_mode_only);
  RUN_TEST(test_an_sms_to_a_stranger_that_waits_when_the_mode_ends_still_leaves);
  RUN_TEST(test_the_radio_runs_in_the_mode_although_the_parents_did_not_allow_it);
  RUN_TEST(test_the_radio_can_be_switched_off_and_on_again_without_a_restart);
  RUN_TEST(test_a_radio_that_does_not_start_is_told_and_can_be_tried_again);
  RUN_TEST(test_with_a_network_the_modem_stays_on);
  RUN_TEST(test_without_a_network_it_searches_at_once_and_then_every_half_hour);
  RUN_TEST(test_the_parents_interval_counts_where_they_set_one);
  RUN_TEST(test_the_automatic_search_can_be_switched_off_and_a_search_by_hand_still_goes);
  RUN_TEST(test_a_network_that_comes_back_is_found_and_brings_the_waiting_message);
  RUN_TEST(test_a_modem_switched_off_by_hand_comes_back_for_a_visit_only);
  RUN_TEST(test_a_visit_is_not_ended_during_a_call);
  RUN_TEST(test_the_receiver_runs_while_it_is_switched_on_in_the_mode);
  RUN_TEST(test_wifi_is_switched_off_at_the_beginning_and_may_be_switched_on_again);
  RUN_TEST(test_the_end_puts_the_parents_rules_back);
  RUN_TEST(test_it_never_ends_by_itself);
  RUN_TEST(test_the_sos_works_in_the_mode_and_its_text_leaves_with_the_next_network);
  RUN_TEST(test_an_sos_with_a_network_leaves_the_radio_as_it_is);
  RUN_TEST(test_an_sos_without_a_network_begins_and_ends_its_radio_emergency_in_the_mode);
  RUN_TEST(test_a_radio_switched_on_in_the_mode_runs_on_when_an_sos_is_ended);
  RUN_TEST(test_the_radio_emergency_of_an_sos_outlasts_the_mode);
  RUN_TEST(test_the_text_of_an_sos_leaves_as_early_in_the_mode_as_without_it);
  RUN_TEST(test_an_sos_while_the_modem_switches_off_gets_a_whole_search);
  RUN_TEST(test_ending_the_mode_while_the_modem_switches_off_leaves_it_on);
  RUN_TEST(test_the_search_after_a_slow_switching_off_lasts_as_long_as_any);
  RUN_TEST(test_a_text_that_is_being_sent_is_not_cut_off_by_the_end_of_a_visit);
  RUN_TEST(test_the_modem_searches_on_after_an_sos_as_long_as_its_text_waits_and_then_spares_the_battery);
  RUN_TEST(test_a_second_sos_switches_the_modem_on_while_the_text_of_the_first_waits);
  RUN_TEST(test_an_sos_contact_that_cannot_be_dialled_neither_waits_nor_keeps_the_modem_on);
  RUN_TEST(test_a_text_the_modem_cannot_send_keeps_it_on_for_a_while_and_that_of_an_sos_until_it_has_left);
  RUN_TEST(test_the_choices_are_words_and_come_back_from_them);
  RUN_TEST(test_it_lasts_over_a_restart_with_what_was_chosen);
  RUN_TEST(test_a_modem_switched_off_by_hand_stays_off_after_a_restart_but_for_the_visits);
  RUN_TEST(test_a_card_that_refuses_the_file_is_asked_again);
  RUN_TEST(test_a_listing_that_leaves_the_file_out_once_does_not_lose_the_mode);
  RUN_TEST(test_a_write_the_card_refuses_is_tried_again);
  RUN_TEST(test_what_is_done_at_the_device_counts_more_than_a_file_not_read_yet);
  RUN_TEST(test_a_modem_that_is_slow_to_switch_off_is_kept_as_switched_off);
  RUN_TEST(test_a_file_read_during_an_sos_does_not_switch_the_modem_off_for_it);
  return UNITY_END();
}
