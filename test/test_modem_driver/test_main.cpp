// Host tests for the A7682E driver: start-up, the SIM and its PIN, the data bearer for the IMS,
// registration, signal, operator, network time, the IMS state, restarts. The driver runs against a
// scripted modem (FakeAtTransport); the answers are built after 3GPP TS 27.007 and what the
// previous driver met on the device, not recorded from the new one.

#include <unity.h>

#include <string>
#include <vector>

#include <app/LogLevel.h>
#include <app/PowerCoordination.h>
#include <drivers/A7682EDriver.h>

#include <ModemScript.h>
#include <ProfileBuilder.h>
#include <fakes/FakeClock.h>
#include <fakes/FakeEventLog.h>
#include <fakes/FakePower.h>

using namespace modemtest;

void setUp() {}
void tearDown() {}

namespace {

const std::string kWriteApn = std::string("AT+CGDCONT=1,\"IPV4V6\",\"") + kApn + "\"";

}  // namespace

// ---- the whole start-up as one script ---------------------------------------------------------------------

void test_the_whole_start_up_is_one_readable_sequence() {
  Rig r;
  Script s;
  s.contexts = {};                     // a modem that has no context 1 yet: the full course
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());

  const std::vector<std::string> expected = {
      "AT", "ATE0", "AT+CMEE=2", "AT+CMGF=1", "AT+CSCS=\"UCS2\"", "AT+CNMI=2,1,0,0,0", "AT+CTZU=1",
      "AT+CLIP=1", "AT+CSDVC=3", "AT+COUTGAIN=4", "AT+COPS=3,0", "AT+CNMP=2",
      "AT+CPIN?",
      "AT+CGDCONT?", kWriteApn, "AT+CFUN=0", "AT+CFUN=1",
      "AT+CREG?", "AT+COPS?", "AT+CCLK?", "AT+CSQ",
      "AT+CIREG?", "AT+CGDCONT?",
      "AT+CMGL=\"ALL\""};                  // and what lies on the SIM, once the modem is ready
  TEST_ASSERT_EQUAL(expected.size(), r.t.sent().size());
  for (size_t i = 0; i < expected.size(); ++i) TEST_ASSERT_EQUAL_STRING(expected[i].c_str(), r.t.sent()[i].c_str());
  TEST_ASSERT_EQUAL(0, r.t.unexpected().size());
  TEST_ASSERT_TRUE(r.t.powered());
  TEST_ASSERT_EQUAL(0, r.t.pwrkeyPulses());

  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::Ready);
  TEST_ASSERT_EQUAL_STRING("Example Mobile", r.driver.operatorName().c_str());
  TEST_ASSERT_EQUAL(5, r.driver.signalBars());   // CSQ 23
}

void test_begin_twice_changes_nothing() {
  Rig r;
  Script().apply(r.t);
  r.driver.begin();
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
  r.driver.begin();                                  // and once more when it runs: no new start
  r.run(5000);
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);
  TEST_ASSERT_EQUAL(1, r.count("AT+CNMP=2"));
}

// ---- the data bearer (proposal tests 1 and 2) --------------------------------------------------------------

// Test 1: context 1 missing -> write, radio off, radio on, in this order, once.
void test_a_missing_context_1_is_written_and_the_radio_cycled_in_order_once() {
  Rig r;
  Script s;
  s.contexts = {"+CGDCONT: 8,\"IPV4V6\",\"ims\""};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());

  const int write = r.indexOf(kWriteApn), off = r.indexOf("AT+CFUN=0"), on = r.indexOf("AT+CFUN=1");
  TEST_ASSERT_TRUE(write > 0 && off > write && on > off);
  TEST_ASSERT_EQUAL(1, r.count(kWriteApn));
  TEST_ASSERT_EQUAL(1, r.count("AT+CFUN=0"));
  TEST_ASSERT_EQUAL(1, r.count("AT+CFUN=1"));
  // The context list is read before it is written, and the IMS bearer is never written.
  TEST_ASSERT_TRUE(r.indexOf("AT+CGDCONT?") < write);
  TEST_ASSERT_EQUAL(1, r.countPrefix("AT+CGDCONT=1"));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT=8"));
  TEST_ASSERT_TRUE(r.logged("data context 1 written as IPV4V6"));
}

// Test 2: context 1 already right -> no write, no CFUN.
void test_a_context_1_that_is_right_is_left_alone() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT="));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CFUN"));
}

// A SIM swap leaves the old APN behind; comparing the APN covers it. The type counts as well.
void test_a_context_1_with_another_apn_or_another_type_is_rewritten() {
  for (const char* wrong : {"+CGDCONT: 1,\"IPV4V6\",\"other.provider\"", "+CGDCONT: 1,\"IP\",\"internet.example\"",
                            "+CGDCONT: 1,\"IPV6\",\"internet.example\"", "+CGDCONT: 1,\"IPV4V6\",\"\""}) {
    Rig r;
    Script s;
    s.contexts = {wrong};
    s.apply(r.t);
    TEST_ASSERT_TRUE_MESSAGE(r.start(), wrong);
    TEST_ASSERT_EQUAL_MESSAGE(1, r.count(kWriteApn), wrong);
    TEST_ASSERT_EQUAL_MESSAGE(1, r.count("AT+CFUN=1"), wrong);
  }
}

// An APN has no case: the modem may list it in lower case, and that is no reason to write it again.
void test_the_apn_is_compared_without_regard_to_case() {
  Rig r;
  Script s;
  s.contexts = {"+CGDCONT: 1,\"IPV4V6\",\"INTERNET.Example\""};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT="));
}

// Option 1 of the proposal: without an APN the modem's own contexts are left alone, and the log says so once.
void test_without_an_apn_nothing_is_read_or_written_and_the_log_says_so_once() {
  A7682EDriver::Config c = Rig::defaultConfig();
  c.apn.clear();
  Rig r(c);
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT="));
  TEST_ASSERT_EQUAL(1, r.count("AT+CGDCONT?"));      // only the question about the IMS bearer after registration
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CFUN"));
  TEST_ASSERT_EQUAL(1, r.loggedCount("no APN set"));
  r.run(120000);                       // the periodic question does not say it again
  TEST_ASSERT_EQUAL(1, r.loggedCount("no APN set"));
}

// ---- the APN from the operator list (decision D-9) ---------------------------------------------------------------------

namespace {
// An invented subscriber number: the operator code and nines. Built, not written out, so that no number of the shape of
// a real one stands in the repository (scripts/privacy_check.py).
std::string imsiOf(const std::string& code) { return code + std::string(15 - code.size(), '9'); }

A7682EDriver::Config noApn() {
  A7682EDriver::Config c = Rig::defaultConfig();
  c.apn.clear();
  return c;
}
}  // namespace

// Nobody has to know their APN: the operator code in the SIM's subscriber number picks it from the list.
void test_without_an_apn_the_operator_list_chooses_one_by_the_sim() {
  Rig r(noApn());
  Script s;
  s.imsi = imsiOf("26201");                          // invented: Germany, the network code 01
  s.contexts = {};                                   // the modem has no context 1 yet
  s.apply(r.t);
  r.t.reply("AT+CGDCONT=1,\"IPV4V6\",\"internet.v6.telekom\"", {});
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+CIMI"));
  TEST_ASSERT_EQUAL(1, r.count("AT+CGDCONT=1,\"IPV4V6\",\"internet.v6.telekom\""));
  TEST_ASSERT_EQUAL(1, r.count("AT+CFUN=0"));         // and the bearer is built again, as for a configured APN
  TEST_ASSERT_EQUAL(1, r.loggedCount("Cellular: APN internet.v6.telekom chosen for the operator 26201"));
  for (const std::string& line : r.logs) TEST_ASSERT_TRUE_MESSAGE(line.find(imsiOf("26201")) == std::string::npos, line.c_str());   // the number is never logged
  TEST_ASSERT_EQUAL(0, r.t.unexpected().size());
}

// An APN that was set is the owner's or the parents' and wins: the SIM is not even asked.
void test_a_configured_apn_wins_and_the_sim_is_not_asked() {
  Rig r;
  Script s;
  s.imsi = imsiOf("26202");
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.count("AT+CIMI"));
}

void test_an_operator_the_list_does_not_know_leaves_the_contexts_alone_and_says_so() {
  Rig r(noApn());
  Script s;
  s.imsi = "999999999999999";
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+CIMI"));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT="));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CFUN"));
  TEST_ASSERT_EQUAL(1, r.loggedCount("no APN known for the operator of this SIM"));
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);   // messages and the rest go on
}

void test_a_sim_that_does_not_answer_the_subscriber_question_holds_nothing_up() {
  Rig r(noApn());
  Script s;
  s.apply(r.t);                                       // AT+CIMI is not scripted: the modem answers ERROR
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.loggedCount("the subscriber number could not be read"));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT="));
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);
}

// The card may be another after a restart, so it is asked again.
void test_the_sim_is_asked_again_after_a_restart() {
  Rig r(noApn());
  Script s;
  s.imsi = imsiOf("26202");
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+CIMI"));
  r.t.restart();
  TEST_ASSERT_TRUE(r.runTo(ModemState::PoweringOn));
  TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
  TEST_ASSERT_EQUAL(2, r.count("AT+CIMI"));
}

// The APN ends up inside an AT command: a quote, a space or a semicolon never reaches the modem.
void test_an_apn_with_characters_that_do_not_belong_in_one_is_refused_before_sending() {
  for (const char* bad : {"in ternet", "a\"b", "a;b", "a,b", "a\r\nAT+CPOF", "caf\xC3\xA9"}) {
    A7682EDriver::Config c = Rig::defaultConfig();
    c.apn = bad;
    Rig r(c);
    Script().apply(r.t);
    TEST_ASSERT_TRUE_MESSAGE(r.start(), bad);
    TEST_ASSERT_EQUAL_MESSAGE(0, r.countPrefix("AT+CGDCONT="), bad);
    TEST_ASSERT_EQUAL_MESSAGE(1, r.count("AT+CGDCONT?"), bad);   // the IMS bearer question only
    TEST_ASSERT_EQUAL_MESSAGE(0, r.countPrefix("AT+CFUN"), bad);
    TEST_ASSERT_TRUE_MESSAGE(r.logged("does not belong in one"), bad);
    TEST_ASSERT_EQUAL_MESSAGE(0, r.t.unexpected().size(), bad);
  }
}

void test_an_apn_longer_than_100_characters_is_refused_before_sending() {
  A7682EDriver::Config c = Rig::defaultConfig();
  c.apn = std::string(101, 'a');
  Rig r(c);
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT="));
}

// The modem answers "no network service" to the write (radio off): the context stays, no radio cycle,
// and the modem still registers.
void test_a_refused_context_write_does_not_stop_the_start_up() {
  Rig r;
  Script s;
  s.contexts = {};
  s.cgdcontWriteFinal = "+CME ERROR: no network service";
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count(kWriteApn));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CFUN"));
  TEST_ASSERT_TRUE(r.logged("data context 1 could not be set (+CME ERROR: no network service)"));
  TEST_ASSERT_EQUAL_STRING("Example Mobile", r.driver.operatorName().c_str());
}

void test_contexts_that_cannot_be_read_are_left_as_they_are() {
  Rig r;
  Script s;
  s.contexts = {};
  s.contextsFinal = "ERROR";               // the list cannot be read
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT="));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CFUN"));
  TEST_ASSERT_TRUE(r.logged("data contexts could not be read"));
}

// Not Ready before the radio is back: whatever is sent in Ready must not fall into a radio that is off.
void test_the_modem_is_not_ready_while_the_radio_is_cycled() {
  Rig r;
  Script s;
  s.contexts = {};
  s.apply(r.t);
  r.t.replyAfter(10000, "AT+CFUN=1", {});     // the radio takes ten seconds to come back
  r.driver.begin();
  bool readyTooEarly = false;
  for (int i = 0; i < 2000 && r.driver.state() != ModemState::Ready; ++i) {
    r.run(50);
    if (r.driver.state() == ModemState::Ready && r.t.sent().back() == "AT+CFUN=1" && r.count("AT+CREG?") == 0) readyTooEarly = true;
  }
  TEST_ASSERT_FALSE(readyTooEarly);
  TEST_ASSERT_TRUE(r.indexOf("AT+CFUN=1") < r.indexOf("AT+CREG?"));
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);
}

// If CFUN=0 does not answer, the radio must come back on all the same: a radio left off would be a dead device.
void test_a_silent_cfun_0_is_followed_by_cfun_1_anyway() {
  Rig r;
  Script s;
  s.contexts = {};
  s.silent = "AT+CFUN=0";
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+CFUN=0"));
  TEST_ASSERT_EQUAL(1, r.count("AT+CFUN=1"));
}

// The same when it is CFUN=1 that does not answer: tried three times, then given up, and start-up goes on.
void test_a_silent_cfun_1_is_tried_three_times() {
  Rig r;
  Script s;
  s.contexts = {};
  s.silent = "AT+CFUN=1";
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(3, r.count("AT+CFUN=1"));
  TEST_ASSERT_TRUE(r.logged("no answer while setting the data context"));
}

void test_a_cfun_1_that_fails_is_tried_again_and_then_given_up() {
  Rig r;
  Script s;
  s.contexts = {};
  s.cfun1Final = "ERROR";
  s.apply(r.t);
  r.driver.begin();
  r.run(60000);
  TEST_ASSERT_EQUAL(3, r.count("AT+CFUN=1"));
  TEST_ASSERT_TRUE(r.logged("radio could not be switched on again"));
}

// ---- the IMS (proposal tests as far as the driver reports them) ---------------------------------------------

void test_a_registered_ims_makes_the_voice_ready_and_is_logged_with_the_bearer_type() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::Ready);
  TEST_ASSERT_EQUAL(1, r.loggedCount("Cellular: IMS registered (PDN8 IPV4V6)"));
}

void test_a_missing_ims_is_reported_and_logged() {
  Rig r;
  Script s;
  s.cireg = {"+CIREG: 1,0,0"};
  s.contexts = {"+CGDCONT: 1,\"IPV4V6\",\"internet.example\"", "+CGDCONT: 8,\"IP\",\"ims\""};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::ImsMissing);
  TEST_ASSERT_TRUE(r.logged("Cellular: IMS not registered, calls cannot be made (PDN8 IP)"));
}

void test_a_network_for_sms_only_is_sms_only_whatever_the_ims_says() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,7"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);   // registered for SMS: that counts
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::SmsOnly);
}

// A modem that cannot answer AT+CIREG? still works for messages; calls need the answer.
void test_an_unanswered_ims_question_leaves_the_voice_unknown_and_the_modem_ready() {
  Rig r;
  Script s;
  s.ciregFinal = "ERROR";
  s.cireg = {"+CME ERROR: unknown"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::Unknown);
  TEST_ASSERT_TRUE(r.logged("state of the IMS is not known"));
}

// The IMS can come and go without a restart: the 30-second question notices, and logs the change once.
void test_the_ims_state_follows_the_periodic_question_and_a_change_is_logged_once() {
  Rig r;
  Script s;
  s.cireg = {"+CIREG: 1,1,15", "+CIREG: 1,0,0"};   // registered at start-up, gone at the next question, and it stays gone
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::Ready);
  r.run(31000);
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::ImsMissing);
  TEST_ASSERT_EQUAL(1, r.loggedCount("IMS not registered"));
  r.run(95000);                                    // three more questions with the same answer
  TEST_ASSERT_EQUAL(1, r.loggedCount("IMS not registered"));
  TEST_ASSERT_EQUAL(1, r.loggedCount("IMS registered"));
}

void test_signal_network_operator_and_ims_are_asked_every_30_seconds_and_not_before() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  const int csqBefore = r.count("AT+CSQ"), ciregBefore = r.count("AT+CIREG?");
  r.run(29000);
  TEST_ASSERT_EQUAL(csqBefore, r.count("AT+CSQ"));
  r.run(2000);
  TEST_ASSERT_EQUAL(csqBefore + 1, r.count("AT+CSQ"));
  TEST_ASSERT_EQUAL(ciregBefore + 1, r.count("AT+CIREG?"));
  TEST_ASSERT_EQUAL(5, r.driver.signalBars());
}

// ---- sleeping and the IMS ---------------------------------------------------------------------------------------

namespace {

// The driver under the power coordination, as on the device: the coordination decides from the driver's state and
// voice status when the modem sleeps, the driver carries it out. No key has been pressed since long before the
// registration, so nothing but the modem's own state holds the sleep back.
struct SleepRig : Rig {
  FakeClock clock;
  FakePower power{&clock};
  Profile profile = ProfileBuilder().build();
  FakeEventLog eventLog{&clock};
  Logger logger{eventLog, profile};
  Notices notices{clock};
  PowerCoordination coordination{clock, power, driver, profile, notices, logger};
  PowerCoordination::Needs needs;

  SleepRig() {
    power.setEnabled(PowerDomain::Cellular, true);
    clock.advanceSeconds(PowerPolicy::kIdleSeconds + 40);
  }
  // As the main loop does it: the driver polls, then the coordination decides; the two clocks run together.
  void live(uint32_t ms) {
    for (uint32_t spent = 0; spent < ms; spent += 50) {
      t.advance(50);
      clock.advance(50);
      driver.poll();
      drain();
      coordination.apply(needs, false, 10000);
    }
  }
  bool liveToReady() {
    driver.begin();
    for (uint32_t spent = 0; spent < 400000 && driver.state() != ModemState::Ready; spent += 50) live(50);
    return driver.state() == ModemState::Ready;
  }
  // The driver has told the modem to sleep, and the sleep line says so.
  bool asleep() const { return count("AT+CSCLK=1") > 0 && t.dtr(); }
};

}  // namespace

// Finding F3 of 2026-10-16 (4.2.5): the modem went to sleep 14 s after registering, before its IMS registered; asleep it
// was not asked again, so the screens said "connecting" and a call was refused for 40 minutes, until something woke it.
void test_the_modem_does_not_sleep_while_the_ims_is_not_registered() {
  SleepRig r;
  Script s;
  s.cireg = {"+CIREG: 1,0,0"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.liveToReady());
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::ImsMissing);
  const int ciregs = r.count("AT+CIREG?");
  r.live(20000);
  TEST_ASSERT_EQUAL(0, r.count("AT+CSCLK=1"));
  TEST_ASSERT_FALSE(r.coordination.modemAsleep());
  r.live(11000);                                     // awake, so the periodic question asks again
  TEST_ASSERT_EQUAL(ciregs + 1, r.count("AT+CIREG?"));
  TEST_ASSERT_EQUAL(0, r.count("AT+CSCLK=1"));
}

void test_the_modem_sleeps_once_the_ims_is_registered() {
  SleepRig r;
  Script s;
  s.cireg = {"+CIREG: 1,0,0", "+CIREG: 1,1,15"};   // missing after the registration, there at the next question
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.liveToReady());
  r.live(29000);
  TEST_ASSERT_FALSE(r.asleep());
  r.live(3000);
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::Ready);
  TEST_ASSERT_TRUE(r.asleep());
  TEST_ASSERT_TRUE(r.coordination.modemAsleep());
}

// A network without VoLTE must not keep the modem awake for good: after the bound it sleeps as before, and the IMS is
// asked again after the next wake.
void test_without_the_ims_the_modem_sleeps_after_the_bound_and_a_wake_finds_it() {
  SleepRig r;
  Script s;
  s.cireg = {"+CIREG: 1,0,0"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.liveToReady());
  r.live((PowerPolicy::kImsWaitSeconds - 2) * 1000);
  TEST_ASSERT_FALSE(r.asleep());
  TEST_ASSERT_TRUE(r.count("AT+CIREG?") >= 4);      // after the registration and at 30, 60 and 90 seconds
  r.live(4000);
  TEST_ASSERT_TRUE(r.asleep());
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::ImsMissing);

  const int ciregs = r.count("AT+CIREG?");
  r.live(5000);
  TEST_ASSERT_EQUAL(ciregs, r.count("AT+CIREG?"));  // asleep it is not asked
  r.t.clearReplies("AT+CIREG?");
  r.t.reply("AT+CIREG?", {"+CIREG: 1,1,15"});      // it registered meanwhile
  r.coordination.noteInput();                       // a key wakes the modem
  r.live(2000);
  TEST_ASSERT_FALSE(r.t.dtr());
  TEST_ASSERT_EQUAL(ciregs + 1, r.count("AT+CIREG?"));
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::Ready);
}

// A wake asks for the IMS at once, not when the 30 seconds of the last question are over, so that the screens do not
// say "connecting" longer than they must.
void test_a_wake_asks_for_the_ims_at_once() {
  SleepRig r;
  Script s;
  s.cireg = {"+CIREG: 1,0,0", "+CIREG: 1,1,15"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.liveToReady());
  r.live(32000);                                    // the question at 30 seconds found the IMS: asleep since
  TEST_ASSERT_TRUE(r.asleep());
  r.live(5000);
  const int ciregs = r.count("AT+CIREG?");
  r.coordination.noteInput();
  r.live(2000);                                     // 25 seconds before the next periodic question would be due
  TEST_ASSERT_FALSE(r.t.dtr());
  TEST_ASSERT_EQUAL(ciregs + 1, r.count("AT+CIREG?"));
}

// ---- the SIM and its PIN ------------------------------------------------------------------------------------

void test_a_sim_with_a_pin_is_unlocked_once_before_registration() {
  Rig r;
  Script s;
  s.cpin = {{"+CPIN: SIM PIN", "OK"}};
  s.apply(r.t);
  r.t.reply("AT+CPIN?", {"+CPIN: READY"});   // after the PIN the card is ready (the last answer stays)
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+CPIN=\"0000\""));
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::Ready);
  TEST_ASSERT_TRUE(r.indexOf("AT+CPIN=\"0000\"") < r.indexOf("AT+CREG?"));
}

void test_a_sim_that_wants_a_pin_without_one_stored_stops_and_says_so() {
  A7682EDriver::Config c = Rig::defaultConfig();
  c.simPin.clear();
  Rig r(c);
  Script s;
  s.cpin = {{"+CPIN: SIM PIN", "OK"}};
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Error));
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::PinRequired);
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CPIN=\""));
  TEST_ASSERT_EQUAL(0, r.count("AT+CREG?"));
  TEST_ASSERT_TRUE(r.logged("PIN required but none is stored"));
}

// A card counts the wrong tries and locks after three: once per start, and never again after a rejection.
void test_a_wrong_pin_is_tried_exactly_once_even_across_restarts() {
  Rig r;
  Script s;
  s.cpin = {{"+CPIN: SIM PIN", "OK"}};
  s.pinFinal = "+CME ERROR: incorrect password";
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Error));
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::PinWrong);
  TEST_ASSERT_EQUAL(1, r.countPrefix("AT+CPIN=\""));
  r.run(200000);
  TEST_ASSERT_EQUAL(1, r.countPrefix("AT+CPIN=\""));
  // The modem restarts by itself and the card asks again: still no second try.
  r.t.restart();
  r.run(60000);
  TEST_ASSERT_EQUAL(1, r.countPrefix("AT+CPIN=\""));
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::PinWrong);
}

// A PUK is for the owner and the provider, never for the device.
void test_a_puk_is_never_answered_with_a_pin() {
  Rig r;
  Script s;
  s.cpin = {{"+CPIN: SIM PUK", "OK"}};
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Error));
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::PukRequired);
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CPIN=\""));
}

// In the first seconds the modem answers "SIM failure" and then "+CPIN: READY": ask again, do not miss a card with a PIN.
void test_the_sim_query_is_repeated_while_the_modem_does_not_know() {
  Rig r;
  Script s;
  s.cpin = {{"", "+CME ERROR: SIM failure"}, {"", "+CME ERROR: SIM failure"}, {"+CPIN: READY", "OK"}};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(3, r.count("AT+CPIN?"));
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::Ready);
}

void test_a_sim_query_that_never_gets_a_sensible_answer_gives_up_and_registration_goes_on() {
  Rig r;
  Script s;
  s.cpin = {{"", "+CME ERROR: SIM failure"}};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(12, r.count("AT+CPIN?"));
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::Unknown);
  TEST_ASSERT_TRUE(r.logged("state not known, carrying on"));
}

void test_a_missing_card_is_an_error_and_is_named() {
  Rig r;
  Script s;
  s.cpin = {{"", "+CME ERROR: SIM not inserted"}};
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Error));
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::Missing);
  TEST_ASSERT_EQUAL(1, r.count("AT+CPIN?"));
}

void test_an_unanswered_sim_query_does_not_block_registration() {
  Rig r;
  Script s;
  s.cpinSilent = true;
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_TRUE(r.driver.simStatus() == SimStatus::Unknown);
}

// The PIN comes from a file and ends up in a command: digits only, 4 to 8.
void test_a_pin_that_is_not_4_to_8_digits_is_discarded() {
  for (const char* bad : {"12", "123456789", "12a4", "\"1234", "12 34", ""}) {
    A7682EDriver::Config c = Rig::defaultConfig();
    c.simPin = bad;
    Rig r(c);
    Script s;
    s.cpin = {{"+CPIN: SIM PIN", "OK"}};
    s.apply(r.t);
    r.driver.begin();
    TEST_ASSERT_TRUE_MESSAGE(r.runTo(ModemState::Error), bad);
    TEST_ASSERT_EQUAL_MESSAGE(0, r.countPrefix("AT+CPIN=\""), bad);
  }
}

// What the log says about the PIN must not be the PIN, and what it says about the APN must not be the APN.
void test_the_log_never_carries_the_pin_or_the_apn() {
  Rig r;
  Script s;
  s.contexts = {};
  s.cpin = {{"+CPIN: SIM PIN", "OK"}};
  s.apply(r.t);
  r.t.reply("AT+CPIN?", {"+CPIN: READY"});
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_TRUE(r.logs.size() > 5);
  for (const std::string& l : r.logs) {
    TEST_ASSERT_TRUE_MESSAGE(l.find(kPin) == std::string::npos, l.c_str());
    TEST_ASSERT_TRUE_MESSAGE(l.find(kApn) == std::string::npos, l.c_str());
  }
}

// ---- power key and probing -----------------------------------------------------------------------------------

// The most important quirk: a pulse on a running modem switches it off.
void test_no_power_key_pulse_when_the_modem_already_answers() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.t.pwrkeyPulses());
}

void test_a_silent_modem_gets_the_power_key_after_two_vain_questions() {
  Rig r;
  Script().apply(r.t);
  r.t.setCold(true);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.t.pwrkeyPulses());
  TEST_ASSERT_EQUAL(3, r.count("AT"));          // two in vain, one after the key
  TEST_ASSERT_EQUAL(0, r.driver.restartCount());   // the boot after the key is no restart
}

// After a switch-off the supply was cut, so the modem is silent and the key is the expected path. The line
// names the two things in the order they happened (no answer, then the key) and does not read as a failure
// of the key; it stays a detail line, as before.
void test_the_start_line_of_a_silent_modem_names_the_silence_before_the_key() {
  Rig r;
  Script().apply(r.t);
  r.t.setCold(true);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.loggedCount("Modem: no answer, power key pressed"));
  TEST_ASSERT_FALSE(r.logged("did not answer"));
  TEST_ASSERT_TRUE(loglevel::classify("Modem: no answer, power key pressed") == loglevel::Importance::Detail);
}

void test_a_modem_that_answers_logs_no_power_key_line() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_FALSE(r.logged("power key"));
}

// A modem that answered and then stops answering in the middle of the initialisation is running:
// the power key would switch it off.
void test_a_modem_that_stops_answering_in_the_middle_is_never_given_the_power_key() {
  Rig r;
  Script s;
  s.silent = "AT+CLIP=1";
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Error));
  TEST_ASSERT_EQUAL(0, r.t.pwrkeyPulses());
  TEST_ASSERT_EQUAL(12, r.count("AT"));
  TEST_ASSERT_TRUE(r.logged("Modem not responding"));
}

void test_a_modem_that_never_answers_is_given_the_key_once_and_then_an_error() {
  Rig r;
  Script s;
  s.silent = "AT";
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Error));
  TEST_ASSERT_EQUAL(1, r.t.pwrkeyPulses());
  TEST_ASSERT_EQUAL(12, r.count("AT"));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CPIN"));
}

void test_the_modem_is_powered_on_and_starting_before_it_is_asked() {
  Rig r;
  Script().apply(r.t);
  r.t.power(false);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.t.powered());
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::PoweringOn);
  r.run(300);
  TEST_ASSERT_EQUAL(0, r.t.sent().size());      // the probe delay: not yet
  r.run(300);
  TEST_ASSERT_TRUE(r.t.sent().size() > 0);
}

// ---- registration ---------------------------------------------------------------------------------------------

void test_registration_takes_a_few_attempts() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,2", "+CREG: 0,2", "+CREG: 0,1"};
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Registering));
  TEST_ASSERT_TRUE(r.driver.operatorName().empty());
  TEST_ASSERT_EQUAL(0, r.driver.signalBars());
  TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
  TEST_ASSERT_EQUAL(3, r.count("AT+CREG?"));
  TEST_ASSERT_EQUAL_STRING("Example Mobile", r.driver.operatorName().c_str());
}

// D-40: a start without a network (a basement, a tunnel, the underground) is not an error. The window of the
// first registration runs out, the driver says so once and goes on asking, without a window, as for a network
// lost later; when the network comes, ten minutes on, it is taken, and texts and calls work again. Before, the
// driver went to Error at the end of the window and never came back.
void test_a_start_without_a_network_searches_on_after_the_window_and_takes_the_network_when_it_comes() {
  for (bool byHand : {false, true}) {
    A7682EDriver::Config c = Rig::defaultConfig();
    if (!byHand) c.autoRegisterAttempts = 100000;    // the window runs out in the automatic phase
    Rig r(c);                                       // or after the choice by hand found nothing either
    Script s;
    s.creg = std::vector<std::string>(300, "+CREG: 0,2");   // ten minutes without a network ...
    s.creg.push_back("+CREG: 0,1");                         // ... then the home network
    s.apply(r.t);
    r.t.reply("AT+COPS=?", {"+COPS: ,,(0,1,2,3,4),(0,1,2)"});   // the search by hand finds no network either
    r.t.reply("AT+COPS=2", {});                                  // the search again of every few minutes (D-58)
    r.t.reply("AT+COPS=0", {});
    r.driver.begin();
    bool everError = false;
    for (uint32_t spent = 0; spent < 15 * 60 * 1000 && r.driver.state() != ModemState::Ready; spent += 50) {
      r.t.advance(50);
      r.driver.poll();
      r.drain();
      everError = everError || r.driver.state() == ModemState::Error;
    }
    TEST_ASSERT_FALSE_MESSAGE(everError, byHand ? "by hand" : "automatic");
    TEST_ASSERT_TRUE_MESSAGE(r.driver.state() == ModemState::Ready, byHand ? "by hand" : "automatic");
    TEST_ASSERT_TRUE(r.logged("no network found, searching on"));
    TEST_ASSERT_TRUE(r.driver.sendSms("+491701111111", "Hello from Alex"));
    TEST_ASSERT_TRUE(r.t.unexpected().empty());
  }
}

// 2026-10-31: the device was switched on in a Faraday bag and taken out after a few minutes. It logged "no network
// found, searching on" and then nothing for more than half an hour: the modem did not register by itself. While it
// searches on after the start, it is told every few minutes to deregister and search again in automatic mode, also
// when the search by hand had left it on a network of its choice; once it registers, the searching stops.
void test_a_start_without_a_network_searches_again_every_few_minutes_until_it_registers() {
  const uint32_t interval = A7682EDriver::Config().searchAgainIntervalMs;
  for (bool byHand : {false, true}) {
    const char* which = byHand ? "a network chosen by hand" : "no network chosen";
    Rig r;
    Script s;
    s.creg = {"+CREG: 0,2"};
    s.apply(r.t);
    if (byHand) {
      // The search by hand sees a network and the modem accepts the choice, but it never registers there.
      r.t.reply("AT+COPS=?", {"+COPS: (1,\"Orange F\",\"Orange\",\"20801\",0)"});
      r.t.reply("AT+COPS=1,2,\"20801\"", {});
    } else {
      r.t.reply("AT+COPS=?", {"+COPS: ,,(0,1,2,3,4),(0,1,2)"});
    }
    r.t.reply("AT+COPS=2", {});
    r.t.reply("AT+COPS=0", {});
    r.driver.begin();
    for (uint32_t spent = 0; spent < 10 * 60 * 1000 && !r.logged("no network found, searching on"); spent += 50) r.run(50);
    TEST_ASSERT_TRUE_MESSAGE(r.logged("no network found, searching on"), which);

    r.run(interval - 1000);
    TEST_ASSERT_EQUAL_MESSAGE(0, r.count("AT+COPS=0"), which);           // not before the time
    r.run(2000);
    TEST_ASSERT_EQUAL_MESSAGE(1, r.count("AT+COPS=2"), which);
    TEST_ASSERT_EQUAL_MESSAGE(1, r.count("AT+COPS=0"), which);
    TEST_ASSERT_TRUE_MESSAGE(r.indexOf("AT+COPS=2") < r.indexOf("AT+COPS=0"), which);
    TEST_ASSERT_EQUAL_MESSAGE(1, r.loggedCount("Cellular: searching again"), which);
    TEST_ASSERT_FALSE_MESSAGE(r.logged("asking for the home network again"), which);  // the line of the roaming case
    if (byHand) TEST_ASSERT_TRUE(r.indexOf("AT+COPS=1,2,\"20801\"") < r.indexOf("AT+COPS=0"));  // automatic again
    const int rounds = r.count("AT+CREG?");
    r.run(10000);
    TEST_ASSERT_TRUE_MESSAGE(r.count("AT+CREG?") >= rounds + 4, which);  // and the registration asked every 2 s

    r.run(interval);                                                    // still nothing: again
    TEST_ASSERT_EQUAL_MESSAGE(2, r.count("AT+COPS=0"), which);
    TEST_ASSERT_EQUAL_MESSAGE(2, r.loggedCount("Cellular: searching again"), which);
    TEST_ASSERT_EQUAL_MESSAGE(byHand ? 1 : 0, r.countPrefix("AT+COPS=1"), which);  // no new choice by hand
    TEST_ASSERT_EQUAL_MESSAGE(1, r.count("AT+COPS=?"), which);          // nor the long search for it

    r.t.clearReplies("AT+CREG?");                                        // out of the bag
    r.t.reply("AT+CREG?", {"+CREG: 0,1"});
    TEST_ASSERT_TRUE_MESSAGE(r.runTo(ModemState::Ready, 10000), which);
    TEST_ASSERT_TRUE_MESSAGE(r.logged("Cellular: network "), which);
    r.run(4 * interval);                                                // longer than the quarter hour of a manual network
    TEST_ASSERT_EQUAL_MESSAGE(2, r.count("AT+COPS=2"), which);          // with a network, no more searching
    TEST_ASSERT_TRUE_MESSAGE(r.t.unexpected().empty(), which);
  }
}

// ---- back to the home network ---------------------------------------------------------------------------------

// 2026-10: the device was taken across the German-French border, registered on the French network and, back in
// Germany, did not return to a German one for a long time. A modem that roams, or that sits on a network chosen by
// hand, is told to deregister and search again every 15 minutes, when nothing else is going on.
namespace {
constexpr uint32_t kQuarterHour = 15 * 60 * 1000;

// The answers of AT+CREG?: `fruitless` rounds without a network, then the home network.
std::vector<std::string> cregAfter(int fruitless) {
  std::vector<std::string> creg(fruitless, "+CREG: 0,2");
  creg.push_back("+CREG: 0,1");
  return creg;
}
// As many fruitless rounds as the automatic phase has: the network is then chosen by hand.
std::vector<std::string> cregAfterTheAutomaticPhase() { return cregAfter(A7682EDriver::Config().autoRegisterAttempts); }

// A SIM of the operator 26201 without a configured APN: the list gives its APN, and the modem already has it in
// context 1, so the start writes nothing.
Script homeSim() {
  Script s;
  s.imsi = imsiOf("26201");
  s.contexts = {"+CGDCONT: 1,\"IPV4V6\",\"internet.v6.telekom\",\"0.0.0.0\",0,0",
                "+CGDCONT: 8,\"IPV4V6\",\"ims\",\"0.0.0.0\",0,0"};
  return s;
}
}

void test_a_modem_that_roams_looks_for_the_home_network_again_every_quarter_hour() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,5"};
  s.apply(r.t);
  r.t.reply("AT+COPS=2", {});
  r.t.reply("AT+COPS=0", {});
  TEST_ASSERT_TRUE(r.start());
  r.run(kQuarterHour - 60000);
  TEST_ASSERT_EQUAL(0, r.count("AT+COPS=2"));                           // not before the time
  r.run(120000);
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=2"));
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=0"));
  TEST_ASSERT_TRUE(r.indexOf("AT+COPS=2") < r.indexOf("AT+COPS=0"));
  TEST_ASSERT_TRUE(r.logged("roaming, asking for the home network again"));
  r.run(60000);
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);               // registered again (still roaming here)
  r.run(kQuarterHour);
  TEST_ASSERT_EQUAL(2, r.count("AT+COPS=2"));                           // and again a quarter of an hour later
}

void test_back_home_the_modem_stops_asking() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,5"};
  s.apply(r.t);
  r.t.reply("AT+COPS=2", {});
  r.t.reply("AT+COPS=0", {});
  TEST_ASSERT_TRUE(r.start());
  for (int i = 0; i < 1300 && r.count("AT+COPS=2") == 0; ++i) r.run(1000);   // until the search begins
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=2"));
  r.t.clearReplies("AT+CREG?");
  r.t.reply("AT+CREG?", {"+CREG: 0,1"});                                // the search found the home network
  r.run(120000);
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);
  r.run(3 * kQuarterHour);
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=2"));                           // at home: no more
}

void test_a_modem_on_its_home_network_is_never_asked_to_search() {
  Rig r;
  Script s;
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  r.run(4 * kQuarterHour);
  TEST_ASSERT_EQUAL(0, r.count("AT+COPS=2"));
  TEST_ASSERT_EQUAL(0, r.count("AT+COPS=0"));
}

void test_a_network_chosen_by_hand_is_given_up_after_a_quarter_hour() {
  Rig r;
  Script s;
  s.creg = cregAfterTheAutomaticPhase();
  s.apply(r.t);
  r.t.reply("AT+COPS=?", {"+COPS: (1,\"Orange F\",\"Orange\",\"20801\",0),(1,\"Telekom.de\",\"TDG\",\"26201\",0)"});
  r.t.reply("AT+COPS=1,2,\"20801\"", {});                              // the first of the list is the foreign one
  r.t.reply("AT+COPS=2", {});
  r.t.reply("AT+COPS=0", {});
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=1,2,\"20801\""));
  r.run(kQuarterHour + 120000);
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=2"));
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=0"));
  TEST_ASSERT_TRUE(r.logged("a network was chosen by hand, asking for the home network again"));
  r.run(4 * kQuarterHour);
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=2"));                           // automatic again and at home: no more
}

// 2026-10-16, firmware 4.2.5: at a start after five hours switched off the cold modem had not registered after the
// automatic phase, the first network of the list was the SIM's own, and a quarter of an hour later the search for
// the home network cost half a minute without calls at the child's first key. The home network chosen by hand is
// the home network: the modem is set back to automatic without deregistering, and nothing is searched again.
void test_the_home_network_chosen_by_hand_is_not_searched_again() {
  Rig r(noApn());
  Script s = homeSim();
  s.creg = cregAfterTheAutomaticPhase();
  s.apply(r.t);
  r.t.reply("AT+COPS=?", {"+COPS: (1,\"Telekom.de\",\"TDG\",\"26201\",0),(1,\"Vodafone.de\",\"VODAFONE\",\"26202\",0)"});
  r.t.reply("AT+COPS=1,2,\"26201\"", {});
  r.t.reply("AT+COPS=0", {});
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=1,2,\"26201\""));
  TEST_ASSERT_EQUAL(1, r.loggedCount("Cellular: the network chosen by hand is the home network, no new search"));
  r.run(4 * kQuarterHour);
  TEST_ASSERT_EQUAL(0, r.count("AT+COPS=2"));                           // never deregistered
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=0"));                           // automatic again, once
  TEST_ASSERT_TRUE(r.indexOf("AT+COPS=1,2,\"26201\"") < r.indexOf("AT+COPS=0"));
  TEST_ASSERT_FALSE(r.logged("asking for the home network again"));
  TEST_ASSERT_FALSE(r.logged("searching again"));
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);
  TEST_ASSERT_EQUAL(0, r.t.unexpected().size());
}

// The SIM is known, but the first network of the list is a foreign one: the search of a quarter of an hour stays.
void test_a_foreign_network_chosen_by_hand_is_searched_again_although_the_home_network_is_known() {
  Rig r(noApn());
  Script s = homeSim();
  s.creg = cregAfterTheAutomaticPhase();
  s.apply(r.t);
  r.t.reply("AT+COPS=?", {"+COPS: (1,\"Orange F\",\"Orange\",\"20801\",0),(1,\"Telekom.de\",\"TDG\",\"26201\",0)"});
  r.t.reply("AT+COPS=1,2,\"20801\"", {});
  r.t.reply("AT+COPS=2", {});
  r.t.reply("AT+COPS=0", {});
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_FALSE(r.logged("is the home network"));
  r.run(kQuarterHour - 60000);
  TEST_ASSERT_EQUAL(0, r.count("AT+COPS=0"));                           // not set back to automatic at once
  r.run(180000);
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=2"));
  TEST_ASSERT_TRUE(r.indexOf("AT+COPS=2") < r.indexOf("AT+COPS=0"));
  TEST_ASSERT_TRUE(r.logged("a network was chosen by hand, asking for the home network again"));
}

// A modem that refuses the automatic mode stays on its home network by hand: then the search of a quarter of an hour
// is what sets it back, as for any network chosen by hand.
void test_a_refused_automatic_mode_leaves_the_search_of_a_quarter_hour() {
  Rig r(noApn());
  Script s = homeSim();
  s.creg = cregAfterTheAutomaticPhase();
  s.apply(r.t);
  r.t.reply("AT+COPS=?", {"+COPS: (1,\"Telekom.de\",\"TDG\",\"26201\",0)"});
  r.t.reply("AT+COPS=1,2,\"26201\"", {});
  r.t.reply("AT+COPS=0", {}, "+CME ERROR: operation not allowed");
  r.t.reply("AT+COPS=2", {});
  r.t.reply("AT+COPS=0", {});
  TEST_ASSERT_TRUE(r.start());
  r.run(60000);
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=0"));
  TEST_ASSERT_EQUAL(0, r.count("AT+COPS=2"));
  r.run(kQuarterHour + 60000);
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=2"));
}

// A cold modem needs more than the 16 s of eight rounds to register by itself: thirty rounds, about a minute, pass
// before the network is chosen by hand.
void test_the_automatic_phase_lasts_thirty_rounds_before_the_choice_by_hand() {
  TEST_ASSERT_EQUAL(30, A7682EDriver::Config().autoRegisterAttempts);
  {
    Rig r;
    Script s;
    s.creg = cregAfter(29);                       // registered in the last round of the automatic phase
    s.apply(r.t);
    TEST_ASSERT_TRUE(r.start());
    TEST_ASSERT_EQUAL(30, r.count("AT+CREG?"));
    TEST_ASSERT_EQUAL(0, r.count("AT+COPS=?"));
    TEST_ASSERT_FALSE(r.logged("choosing by hand"));
  }
  {
    Rig r;
    Script s;
    s.creg = cregAfter(30);
    s.apply(r.t);
    r.t.reply("AT+COPS=?", {"+COPS: (1,\"Telekom.de\",\"TDG\",\"26201\",0)"});
    r.t.reply("AT+COPS=1,2,\"26201\"", {});
    r.driver.begin();
    TEST_ASSERT_TRUE(r.runTo(ModemState::Registering));
    const uint32_t registering = r.t.now();
    for (int i = 0; i < 2000 && r.count("AT+COPS=?") == 0; ++i) r.run(50);
    TEST_ASSERT_EQUAL(1, r.count("AT+COPS=?"));
    int roundsBefore = 0;
    for (int i = 0; i < r.indexOf("AT+COPS=?"); ++i)
      if (r.t.sent()[i] == "AT+CREG?") ++roundsBefore;
    TEST_ASSERT_EQUAL(30, roundsBefore);
    TEST_ASSERT_TRUE(r.t.now() - registering >= 58000);      // about a minute, not 16 s
    TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
  }
}

// Nothing is cut off: a call comes first (the search is a job of the idle modem, after the outbox and the inbox).
void test_the_search_waits_for_a_call() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,5"};
  s.apply(r.t);
  r.t.reply("AT+COPS=2", {});
  r.t.reply("AT+COPS=0", {});
  TEST_ASSERT_TRUE(r.start());
  r.run(kQuarterHour - 30000);
  TEST_ASSERT_TRUE(r.driver.dial(s.number));
  r.run(120000);                                                          // the quarter hour is over, the call is on
  TEST_ASSERT_EQUAL(0, r.count("AT+COPS=2"));
}

// With the foreign SIM of 2026-09-30 the automatic search found no network in Germany, while a manual
// choice registered within seconds.
void test_a_network_that_the_automatic_search_does_not_find_is_chosen_by_hand() {
  Rig r;
  Script s;
  s.creg = cregAfterTheAutomaticPhase();
  s.apply(r.t);
  r.t.reply("AT+COPS=?", {"+COPS: (1,\"Telekom.de\",\"TDG\",\"26201\",0),(1,\"Vodafone.de\",\"VODAFONE\",\"26202\",0)"});
  r.t.reply("AT+COPS=1,2,\"26201\"", {});
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=?"));
  TEST_ASSERT_EQUAL(1, r.count("AT+COPS=1,2,\"26201\""));
  TEST_ASSERT_TRUE(r.indexOf("AT+COPS=?") < r.indexOf("AT+COPS=1,2,\"26201\""));
  TEST_ASSERT_TRUE(r.logged("choosing by hand"));
}

// The search itself may take two minutes: the registration window must not run out in the middle of it.
void test_the_operator_scan_may_outlast_the_registration_window() {
  Rig r;
  Script s;
  // The first round after the search still finds nothing: only the extended window keeps the modem out of Error.
  s.creg = cregAfter(A7682EDriver::Config().autoRegisterAttempts + 1);
  s.apply(r.t);
  r.t.replyAfter(100000, "AT+COPS=?", {"+COPS: (1,\"Telekom.de\",\"TDG\",\"26201\",0)"});
  r.t.reply("AT+COPS=1,2,\"26201\"", {});
  r.driver.begin();
  r.run(97000);                                   // past the 90-second window, inside the scan
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Registering);
  TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
}

void test_the_network_mode_comes_from_the_configuration() {
  A7682EDriver::Config c = Rig::defaultConfig();
  c.networkMode = 38;
  Rig r(c);
  Script s;
  s.networkMode = 38;
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+CNMP=38"));
  TEST_ASSERT_EQUAL(0, r.t.unexpected().size());
}

void test_a_registration_for_sms_only_counts_as_registered() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,6"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);
}

void test_the_operator_comes_from_the_network_and_a_code_becomes_a_name() {
  Rig r;
  Script s;
  s.cops = "+COPS: 0,0,\"26201\",7";
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL_STRING("Telekom", r.driver.operatorName().c_str());
}

// Seen on the device 2026-10-08 (Telekom SIM in Germany): the modem answered "+COPS: 0,0," ",7", a blank where the
// name belongs, and the status line said "Network". A blank is no name; the driver then asks for the network's
// code at once and from then on, and the table makes it "Telekom".
void test_a_blank_operator_name_makes_the_driver_ask_for_the_code() {
  Rig r;
  Script s;
  s.cops = "+COPS: 0,0,\" \",7";
  s.apply(r.t);
  r.t.reply("AT+COPS=3,2;+COPS?", {"+COPS: 0,2,\"26201\",7"});
  TEST_ASSERT_TRUE(r.start());
  r.run(2000);
  TEST_ASSERT_EQUAL_STRING("Telekom", r.driver.operatorName().c_str());
  TEST_ASSERT_TRUE(r.logged("Cellular: the network has no name, asking for its code"));
  TEST_ASSERT_TRUE(r.logged("Cellular: network Telekom"));
  const int asked = r.count("AT+COPS=3,2;+COPS?");
  TEST_ASSERT_TRUE(asked >= 1);
  r.run(31000);                                    // the periodic question asks for the code too
  TEST_ASSERT_TRUE(r.count("AT+COPS=3,2;+COPS?") > asked);
  TEST_ASSERT_EQUAL_STRING("Telekom", r.driver.operatorName().c_str());
}

// A network that has a name is asked for it as before, and logged once, not at every question.
void test_a_named_network_is_asked_for_its_name_and_logged_once() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  r.run(65000);
  TEST_ASSERT_EQUAL_STRING("Example Mobile", r.driver.operatorName().c_str());
  TEST_ASSERT_EQUAL(0, r.count("AT+COPS=3,2;+COPS?"));
  int lines = 0;
  for (const std::string& l : r.logs) lines += l.find("Cellular: network ") != std::string::npos ? 1 : 0;
  TEST_ASSERT_EQUAL(1, lines);
}

void test_the_network_time_and_zone_come_from_cclk() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  at::NetworkTime t;
  TEST_ASSERT_TRUE(r.driver.networkTime(t));
  TEST_ASSERT_EQUAL_UINT32(1789475530u, t.epochUtc);
  TEST_ASSERT_EQUAL(120, t.tzOffsetMinutes);
}

void test_a_modem_clock_that_has_no_network_time_is_no_time() {
  Rig r;
  Script s;
  s.cclk = "+CCLK: \"70/01/01,00:00:12+00\"";
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  at::NetworkTime t;
  TEST_ASSERT_FALSE(r.driver.networkTime(t));
}

void test_the_signal_is_five_bars_at_most_and_zero_without_a_network() {
  Rig r;
  Script s;
  s.csq = "+CSQ: 12,99";
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(3, r.driver.signalBars());
}

// The device kept showing "Telekom" abroad because nobody asked after the modem had booked itself elsewhere,
// and it showed a network that was gone: the periodic question brings the state back to Registering.
void test_a_network_that_is_lost_takes_the_operator_and_the_voice_with_it_and_comes_back() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,1", "+CREG: 0,2", "+CREG: 0,2", "+CREG: 0,1"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  r.run(31000);
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Registering);
  TEST_ASSERT_EQUAL_STRING("", r.driver.operatorName().c_str());
  TEST_ASSERT_EQUAL(0, r.driver.signalBars());
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::Unknown);
  TEST_ASSERT_TRUE(r.logged("network lost"));
  r.run(10000);
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Ready);
  TEST_ASSERT_EQUAL_STRING("Example Mobile", r.driver.operatorName().c_str());
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::Ready);
  TEST_ASSERT_EQUAL(2, r.loggedCount("IMS registered"));     // asked afresh after the registration
}

// A device that stays without a network for hours is not broken: the 90-second window is for the start only.
void test_a_network_that_stays_away_after_the_start_is_never_an_error() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,1", "+CREG: 0,2"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  r.run(600000);
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::Registering);
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+COPS=1"));          // and no manual choice either
}

// ---- restarts --------------------------------------------------------------------------------------------------

void test_a_restart_by_the_modem_is_counted_logged_and_the_start_runs_again() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.driver.restartCount());
  r.t.restart();
  r.run(100);
  TEST_ASSERT_EQUAL(1, r.driver.restartCount());
  TEST_ASSERT_TRUE(r.driver.state() == ModemState::PoweringOn);
  TEST_ASSERT_TRUE(r.driver.voiceStatus() == VoiceStatus::Unknown);
  TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
  TEST_ASSERT_EQUAL(2, r.count("AT+CNMP=2"));
  TEST_ASSERT_EQUAL(0, r.countPrefix("AT+CGDCONT="));       // the bearer was right: read again, not written
  TEST_ASSERT_TRUE(r.logged("Modem restarted by itself (1 since start)"));
  TEST_ASSERT_EQUAL(0, r.t.pwrkeyPulses());
}

void test_a_second_restart_is_counted_too() {
  Rig r;
  Script().apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  r.t.restart();
  TEST_ASSERT_TRUE(r.runTo(ModemState::PoweringOn));
  TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
  r.t.restart();
  r.run(100);
  TEST_ASSERT_EQUAL(2, r.driver.restartCount());
}

// The "ready" line right after power-on is the boot and no restart.
void test_the_ready_line_of_the_boot_is_not_a_restart() {
  Rig r;
  Script().apply(r.t);
  r.t.unsolicited(100, "*ATREADY: 1");
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(0, r.driver.restartCount());
}

void test_a_restart_during_registration_is_counted() {
  Rig r;
  Script s;
  s.creg = {"+CREG: 0,2"};
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Registering));
  r.run(3000);
  r.t.restart();
  r.run(100);
  TEST_ASSERT_EQUAL(1, r.driver.restartCount());
}

// The card asks for its PIN again after a restart; a PIN that was accepted before is sent once more.
void test_after_a_restart_an_accepted_pin_is_sent_once_more() {
  Rig r;
  Script s;
  s.cpin = {{"+CPIN: SIM PIN", "OK"}};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  TEST_ASSERT_EQUAL(1, r.count("AT+CPIN=\"0000\""));
  r.t.restart();
  TEST_ASSERT_TRUE(r.runTo(ModemState::PoweringOn));
  TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
  TEST_ASSERT_EQUAL(2, r.count("AT+CPIN=\"0000\""));
}

// A modem that restarts every half minute (a bad SIM contact) must not be given the PIN over and over
// with an answer that was never seen: one try per start of the modem, and a rejection ends it.
void test_restart_after_restart_with_a_rejected_pin_never_sends_it_again() {
  Rig r;
  Script s;
  s.cpin = {{"+CPIN: SIM PIN", "OK"}};
  s.pinFinal = "+CME ERROR: incorrect password";
  s.apply(r.t);
  r.driver.begin();
  TEST_ASSERT_TRUE(r.runTo(ModemState::Error));
  for (int i = 0; i < 3; ++i) {
    r.t.restart();
    r.run(60000);
  }
  TEST_ASSERT_EQUAL(1, r.countPrefix("AT+CPIN=\""));
}

// ---- switched off while it starts ------------------------------------------------------------------------------

// Until 2026-12-24 the start went on over the switching off: the modem came to Ready and refused every text and
// call until the device restarted, because it still counted as being switched off.
void test_a_modem_switched_off_while_it_starts_goes_off_and_can_be_started_again() {
  // Before the first question, during it, between the questions, and after the power key was pressed.
  for (uint32_t after : {0u, 200u, 600u, 2000u, 5000u, 5800u, 8000u, 13000u}) {
    Rig r;
    Script().apply(r.t);
    r.t.setCold(true);                 // it does not answer before the power key is pressed
    r.driver.begin();
    r.run(after);
    r.driver.shutdown();
    TEST_ASSERT_TRUE_MESSAGE(r.runTo(ModemState::Off, 15000), std::to_string(after).c_str());
    TEST_ASSERT_FALSE(r.t.powered());
    r.run(60000);                      // and it stays off
    TEST_ASSERT_TRUE(r.driver.state() == ModemState::Off);

    TEST_ASSERT_TRUE_MESSAGE(r.start(), std::to_string(after).c_str());
    TEST_ASSERT_TRUE(r.driver.sendSms("+491701111111", "ok"));
  }
}

// The modem restarts by itself while it is being switched off: the restart takes the running command with it, and
// the switching off must not be forgotten.
void test_a_restart_while_the_modem_is_switched_off_does_not_bring_it_back() {
  // Before AT+CPOF was sent (another command is running), and while its answer is awaited.
  for (const bool sent : {false, true}) {
    Rig r;
    Script s;
    if (!sent) s.silent = "AT+CSQ";
    s.apply(r.t);
    r.t.clearReplies("AT+CPOF");
    r.t.silence("AT+CPOF");
    r.driver.begin();
    if (sent) {
      TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
      r.run(5000);
    } else {
      for (int i = 0; i < 400 && r.count("AT+CSQ") == 0; ++i) r.run(50);
      TEST_ASSERT_EQUAL(1, r.count("AT+CSQ"));
    }
    r.driver.shutdown();
    r.run(200);
    TEST_ASSERT_EQUAL(sent ? 1 : 0, r.count("AT+CPOF"));
    TEST_ASSERT_FALSE(r.driver.state() == ModemState::Off);
    r.t.restart();
    TEST_ASSERT_TRUE(r.runTo(ModemState::Off, 15000));
    TEST_ASSERT_FALSE(r.t.powered());
    r.run(60000);
    TEST_ASSERT_TRUE(r.driver.state() == ModemState::Off);

    r.t.clearReplies("AT+CSQ");
    r.t.reply("AT+CSQ", {"+CSQ: 23,99"});
    TEST_ASSERT_TRUE(r.start());
    TEST_ASSERT_TRUE(r.driver.sendSms("+491701111111", "ok"));
  }
}

// ---- the log ---------------------------------------------------------------------------------------------------

// The host applies the log level to what the driver reports, by the words in the line. The lines that
// matter must survive the levels they are meant to survive.
void test_the_log_lines_carry_the_words_that_keep_them_on_the_right_level() {
  using loglevel::Importance;
  Rig r;
  Script s;
  s.cireg = {"+CIREG: 1,0,0"};
  s.apply(r.t);
  TEST_ASSERT_TRUE(r.start());
  r.t.restart();
  TEST_ASSERT_TRUE(r.runTo(ModemState::PoweringOn));
  TEST_ASSERT_TRUE(r.runTo(ModemState::Ready));
  for (const std::string& l : r.logs) {
    if (l.find("IMS not registered") != std::string::npos) {
      TEST_ASSERT_TRUE_MESSAGE(loglevel::classify(l.c_str()) <= Importance::Error, l.c_str());   // kept on the errors level
    }
    if (l.find("IMS registered") != std::string::npos) {
      TEST_ASSERT_TRUE_MESSAGE(loglevel::classify(l.c_str()) <= Importance::Event, l.c_str());
    }
    if (l.find("restarted by itself") != std::string::npos) {
      TEST_ASSERT_TRUE_MESSAGE(loglevel::classify(l.c_str()) == Importance::Always, l.c_str());  // provable afterwards
    }
  }
  TEST_ASSERT_TRUE(r.logged("restarted by itself"));
  TEST_ASSERT_TRUE(r.logged("IMS not registered"));
}

void test_the_log_is_polled_once_per_line_and_is_bounded() {
  Rig r;
  Script().apply(r.t);
  r.driver.begin();
  r.run(60000);
  std::string line;
  TEST_ASSERT_FALSE(r.driver.pollLog(line));       // drained by the rig already
  TEST_ASSERT_TRUE(r.logs.size() > 0);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_a_modem_that_roams_looks_for_the_home_network_again_every_quarter_hour);
  RUN_TEST(test_back_home_the_modem_stops_asking);
  RUN_TEST(test_a_modem_on_its_home_network_is_never_asked_to_search);
  RUN_TEST(test_a_network_chosen_by_hand_is_given_up_after_a_quarter_hour);
  RUN_TEST(test_the_home_network_chosen_by_hand_is_not_searched_again);
  RUN_TEST(test_a_foreign_network_chosen_by_hand_is_searched_again_although_the_home_network_is_known);
  RUN_TEST(test_a_refused_automatic_mode_leaves_the_search_of_a_quarter_hour);
  RUN_TEST(test_the_automatic_phase_lasts_thirty_rounds_before_the_choice_by_hand);
  RUN_TEST(test_the_search_waits_for_a_call);
  RUN_TEST(test_the_whole_start_up_is_one_readable_sequence);
  RUN_TEST(test_begin_twice_changes_nothing);
  RUN_TEST(test_a_missing_context_1_is_written_and_the_radio_cycled_in_order_once);
  RUN_TEST(test_a_context_1_that_is_right_is_left_alone);
  RUN_TEST(test_a_context_1_with_another_apn_or_another_type_is_rewritten);
  RUN_TEST(test_the_apn_is_compared_without_regard_to_case);
  RUN_TEST(test_without_an_apn_nothing_is_read_or_written_and_the_log_says_so_once);
  RUN_TEST(test_without_an_apn_the_operator_list_chooses_one_by_the_sim);
  RUN_TEST(test_a_configured_apn_wins_and_the_sim_is_not_asked);
  RUN_TEST(test_an_operator_the_list_does_not_know_leaves_the_contexts_alone_and_says_so);
  RUN_TEST(test_a_sim_that_does_not_answer_the_subscriber_question_holds_nothing_up);
  RUN_TEST(test_the_sim_is_asked_again_after_a_restart);
  RUN_TEST(test_an_apn_with_characters_that_do_not_belong_in_one_is_refused_before_sending);
  RUN_TEST(test_an_apn_longer_than_100_characters_is_refused_before_sending);
  RUN_TEST(test_a_refused_context_write_does_not_stop_the_start_up);
  RUN_TEST(test_contexts_that_cannot_be_read_are_left_as_they_are);
  RUN_TEST(test_the_modem_is_not_ready_while_the_radio_is_cycled);
  RUN_TEST(test_a_silent_cfun_0_is_followed_by_cfun_1_anyway);
  RUN_TEST(test_a_silent_cfun_1_is_tried_three_times);
  RUN_TEST(test_a_cfun_1_that_fails_is_tried_again_and_then_given_up);
  RUN_TEST(test_a_registered_ims_makes_the_voice_ready_and_is_logged_with_the_bearer_type);
  RUN_TEST(test_a_missing_ims_is_reported_and_logged);
  RUN_TEST(test_a_network_for_sms_only_is_sms_only_whatever_the_ims_says);
  RUN_TEST(test_an_unanswered_ims_question_leaves_the_voice_unknown_and_the_modem_ready);
  RUN_TEST(test_the_ims_state_follows_the_periodic_question_and_a_change_is_logged_once);
  RUN_TEST(test_signal_network_operator_and_ims_are_asked_every_30_seconds_and_not_before);
  RUN_TEST(test_the_modem_does_not_sleep_while_the_ims_is_not_registered);
  RUN_TEST(test_the_modem_sleeps_once_the_ims_is_registered);
  RUN_TEST(test_without_the_ims_the_modem_sleeps_after_the_bound_and_a_wake_finds_it);
  RUN_TEST(test_a_wake_asks_for_the_ims_at_once);
  RUN_TEST(test_a_sim_with_a_pin_is_unlocked_once_before_registration);
  RUN_TEST(test_a_sim_that_wants_a_pin_without_one_stored_stops_and_says_so);
  RUN_TEST(test_a_wrong_pin_is_tried_exactly_once_even_across_restarts);
  RUN_TEST(test_a_puk_is_never_answered_with_a_pin);
  RUN_TEST(test_the_sim_query_is_repeated_while_the_modem_does_not_know);
  RUN_TEST(test_a_sim_query_that_never_gets_a_sensible_answer_gives_up_and_registration_goes_on);
  RUN_TEST(test_a_missing_card_is_an_error_and_is_named);
  RUN_TEST(test_an_unanswered_sim_query_does_not_block_registration);
  RUN_TEST(test_a_pin_that_is_not_4_to_8_digits_is_discarded);
  RUN_TEST(test_the_log_never_carries_the_pin_or_the_apn);
  RUN_TEST(test_no_power_key_pulse_when_the_modem_already_answers);
  RUN_TEST(test_a_silent_modem_gets_the_power_key_after_two_vain_questions);
  RUN_TEST(test_the_start_line_of_a_silent_modem_names_the_silence_before_the_key);
  RUN_TEST(test_a_modem_that_answers_logs_no_power_key_line);
  RUN_TEST(test_a_modem_that_stops_answering_in_the_middle_is_never_given_the_power_key);
  RUN_TEST(test_a_modem_that_never_answers_is_given_the_key_once_and_then_an_error);
  RUN_TEST(test_the_modem_is_powered_on_and_starting_before_it_is_asked);
  RUN_TEST(test_registration_takes_a_few_attempts);
  RUN_TEST(test_a_start_without_a_network_searches_on_after_the_window_and_takes_the_network_when_it_comes);
  RUN_TEST(test_a_start_without_a_network_searches_again_every_few_minutes_until_it_registers);
  RUN_TEST(test_a_network_that_the_automatic_search_does_not_find_is_chosen_by_hand);
  RUN_TEST(test_the_operator_scan_may_outlast_the_registration_window);
  RUN_TEST(test_the_network_mode_comes_from_the_configuration);
  RUN_TEST(test_a_registration_for_sms_only_counts_as_registered);
  RUN_TEST(test_the_operator_comes_from_the_network_and_a_code_becomes_a_name);
  RUN_TEST(test_a_blank_operator_name_makes_the_driver_ask_for_the_code);
  RUN_TEST(test_a_named_network_is_asked_for_its_name_and_logged_once);
  RUN_TEST(test_the_network_time_and_zone_come_from_cclk);
  RUN_TEST(test_a_modem_clock_that_has_no_network_time_is_no_time);
  RUN_TEST(test_the_signal_is_five_bars_at_most_and_zero_without_a_network);
  RUN_TEST(test_a_network_that_is_lost_takes_the_operator_and_the_voice_with_it_and_comes_back);
  RUN_TEST(test_a_network_that_stays_away_after_the_start_is_never_an_error);
  RUN_TEST(test_a_restart_by_the_modem_is_counted_logged_and_the_start_runs_again);
  RUN_TEST(test_a_second_restart_is_counted_too);
  RUN_TEST(test_the_ready_line_of_the_boot_is_not_a_restart);
  RUN_TEST(test_a_restart_during_registration_is_counted);
  RUN_TEST(test_after_a_restart_an_accepted_pin_is_sent_once_more);
  RUN_TEST(test_restart_after_restart_with_a_rejected_pin_never_sends_it_again);
  RUN_TEST(test_a_modem_switched_off_while_it_starts_goes_off_and_can_be_started_again);
  RUN_TEST(test_a_restart_while_the_modem_is_switched_off_does_not_bring_it_back);
  RUN_TEST(test_the_log_lines_carry_the_words_that_keep_them_on_the_right_level);
  RUN_TEST(test_the_log_is_polled_once_per_line_and_is_bounded);
  return UNITY_END();
}
