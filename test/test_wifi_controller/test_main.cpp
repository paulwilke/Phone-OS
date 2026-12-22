// Host tests for the Wi-Fi settings and the Wi-Fi controller.

#include <unity.h>

#include <string>
#include <vector>

#include <fakes/FakeWifi.h>

#include <app/WifiController.h>
#include <app/WifiSettings.h>

void setUp() {}
void tearDown() {}

namespace {

uint32_t fixedRandom() { return 12345678u; }
uint32_t smallRandom() { return 42u; }

WifiSettings twoNetworks() {
  WifiSettings s;
  s.addNetwork("HomeNet", "secret-pass");
  s.addNetwork("SecondNet", "");
  s.apSsid = "my-phone";
  s.autoOffMinutes = 5;
  return s;
}

struct Rig {
  FakeWifi wifi;
  WifiController ctl{wifi, fixedRandom};
  explicit Rig(const WifiSettings& s = twoNetworks()) { ctl.configure(s); }
};

}  // namespace

// ---- settings -----------------------------------------------------------------------------------

void test_the_settings_are_validated() {
  WifiSettings s;
  TEST_ASSERT_TRUE(WifiSettings::AddResult::Added == s.addNetwork("a", ""));            // open network
  TEST_ASSERT_TRUE(WifiSettings::AddResult::Added == s.addNetwork("b", "12345678"));    // shortest password
  TEST_ASSERT_TRUE(WifiSettings::AddResult::BadPassword == s.addNetwork("c", "1234567"));
  TEST_ASSERT_TRUE(WifiSettings::AddResult::Added == s.addNetwork("d", std::string(63, 'x')));
  TEST_ASSERT_TRUE(WifiSettings::AddResult::Added == s.addNetwork("d2", ""));
  TEST_ASSERT_TRUE(WifiSettings::AddResult::TooMany == s.addNetwork("e", ""));          // the fifth is one too many
  TEST_ASSERT_EQUAL(4, s.networks.size());
  s.networks.pop_back();
  TEST_ASSERT_TRUE(WifiSettings::AddResult::BadPassword == s.addNetwork("f", std::string(64, 'x')));
  TEST_ASSERT_TRUE(WifiSettings::AddResult::BadName == s.addNetwork("", ""));
  TEST_ASSERT_TRUE(WifiSettings::AddResult::Added == s.addNetwork(std::string(32, 'n'), ""));
  s.networks.pop_back();
  TEST_ASSERT_TRUE(WifiSettings::AddResult::BadName == s.addNetwork(std::string(33, 'n'), ""));

  TEST_ASSERT_FALSE(s.setApPassword("1234"));                      // too short: the random one stays in force
  TEST_ASSERT_EQUAL_STRING("", s.apPassword.c_str());
  TEST_ASSERT_TRUE(s.setApPassword("abcdefgh"));
  TEST_ASSERT_TRUE(s.setApPassword(""));                           // clearing it is allowed
  TEST_ASSERT_EQUAL_STRING("", s.apPassword.c_str());
  TEST_ASSERT_FALSE(s.setApSsid(""));
  TEST_ASSERT_EQUAL_STRING("phone-os", s.apSsid.c_str());
  TEST_ASSERT_TRUE(s.setApSsid("mine"));

  TEST_ASSERT_TRUE(s.setAutoOffMinutes(1));
  TEST_ASSERT_FALSE(s.setAutoOffMinutes(0));
  TEST_ASSERT_EQUAL(1, s.autoOffMinutes);
  TEST_ASSERT_TRUE(s.setAutoOffMinutes(120));
  TEST_ASSERT_FALSE(s.setAutoOffMinutes(9999));
  TEST_ASSERT_EQUAL(120, s.autoOffMinutes);
}

// ---- the controller -----------------------------------------------------------------------------

void test_wifi_is_off_until_someone_asks() {
  Rig r;
  r.ctl.poll(1000);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Off);
  TEST_ASSERT_TRUE(r.wifi.state() == WifiState::Off);
  TEST_ASSERT_FALSE(r.ctl.active());
  TEST_ASSERT_EQUAL(0, r.ctl.secondsLeft(1000));
}

void test_station_connects() {
  Rig r;
  TEST_ASSERT_TRUE(r.ctl.request(WifiMode::Station, 100));
  TEST_ASSERT_EQUAL_STRING("HomeNet", r.wifi.ssid().c_str());
  TEST_ASSERT_EQUAL_STRING("secret-pass", r.wifi.password().c_str());
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connecting);
  r.wifi.finishConnecting(true);
  r.ctl.poll(105);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);
  TEST_ASSERT_EQUAL_STRING("192.168.1.50", r.ctl.address().c_str());
}

void test_station_tries_the_next_network() {
  Rig r;
  r.ctl.request(WifiMode::Station, 100);
  r.wifi.finishConnecting(false);                                   // wrong password
  r.ctl.poll(103);
  TEST_ASSERT_EQUAL_STRING("SecondNet", r.wifi.ssid().c_str());
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connecting);
  // Nothing happens for the whole time of an attempt: this one is over as well.
  r.ctl.poll(103 + WifiController::kAttemptSeconds - 1);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connecting);         // one second short
  r.ctl.poll(103 + WifiController::kAttemptSeconds);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Failed);
  TEST_ASSERT_TRUE(r.ctl.reason() == WifiReason::HomeNetworkUnreachable);
  TEST_ASSERT_TRUE(r.wifi.state() == WifiState::Off);               // the chip is off again
  TEST_ASSERT_FALSE(r.ctl.active());
}

void test_station_without_networks_says_so() {
  Rig r{WifiSettings()};
  TEST_ASSERT_FALSE(r.ctl.request(WifiMode::Station, 100));
  TEST_ASSERT_TRUE(r.ctl.reason() == WifiReason::NoHomeNetwork);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Failed);
  TEST_ASSERT_TRUE(r.wifi.state() == WifiState::Off);
}

void test_access_point_gets_a_random_password() {
  Rig r;
  TEST_ASSERT_TRUE(r.ctl.request(WifiMode::AccessPoint, 100));
  TEST_ASSERT_EQUAL_STRING("my-phone", r.wifi.ssid().c_str());
  TEST_ASSERT_EQUAL_STRING("12345678", r.wifi.password().c_str());
  TEST_ASSERT_EQUAL_STRING("12345678", r.ctl.apPassword().c_str());
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::AccessPoint);
  TEST_ASSERT_EQUAL_STRING("192.168.4.1", r.ctl.address().c_str());
}

void test_the_password_is_padded() {
  FakeWifi wifi;
  WifiController ctl(wifi, smallRandom);
  ctl.configure(twoNetworks());
  ctl.request(WifiMode::AccessPoint, 0);
  TEST_ASSERT_EQUAL_STRING("00000042", ctl.apPassword().c_str());
  TEST_ASSERT_EQUAL_STRING("00000042", wifi.password().c_str());    // the chip accepted it: 8 characters
}

void test_a_configured_password_is_used() {
  WifiSettings s = twoNetworks();
  s.setApPassword("abcdefgh");
  Rig r(s);
  r.ctl.request(WifiMode::AccessPoint, 0);
  TEST_ASSERT_EQUAL_STRING("abcdefgh", r.wifi.password().c_str());
  TEST_ASSERT_EQUAL_STRING("abcdefgh", r.ctl.apPassword().c_str());
}

void test_the_password_is_forgotten_when_off() {
  Rig r;
  r.ctl.request(WifiMode::AccessPoint, 0);
  r.ctl.stop();
  TEST_ASSERT_EQUAL_STRING("", r.ctl.apPassword().c_str());
}

void test_it_switches_itself_off_after_the_idle_time() {
  Rig r;
  r.ctl.request(WifiMode::AccessPoint, 1000);
  r.ctl.poll(1000 + 5 * 60 - 1);
  TEST_ASSERT_TRUE(r.ctl.active());
  r.ctl.poll(1000 + 5 * 60);
  TEST_ASSERT_FALSE(r.ctl.active());
  TEST_ASSERT_TRUE(r.wifi.state() == WifiState::Off);
  TEST_ASSERT_TRUE(r.ctl.reason() == WifiReason::SwitchedOffByItself);
  TEST_ASSERT_EQUAL_STRING("", r.ctl.apPassword().c_str());
}

void test_activity_postpones_the_shutdown() {
  Rig r;
  r.ctl.request(WifiMode::AccessPoint, 0);
  r.ctl.noteActivity(200);
  r.ctl.poll(301);                                                  // without the activity it would be over at 300
  TEST_ASSERT_TRUE(r.ctl.active());
  TEST_ASSERT_EQUAL_UINT32(200 + 300 - 301, r.ctl.secondsLeft(301));
  TEST_ASSERT_EQUAL_UINT32(0, r.ctl.secondsLeft(600));   // past the limit, before the next poll
}

// Seen on the device: the page's clock stood a second ahead of the controller's, and the first request
// after the login switched Wi-Fi off as if it had been idle for the whole unsigned range.
void test_an_activity_a_second_ahead_of_the_controllers_clock_keeps_wifi_on() {
  Rig r;
  r.ctl.request(WifiMode::AccessPoint, 100);
  r.ctl.noteActivity(101);
  r.ctl.poll(100);
  TEST_ASSERT_TRUE(r.ctl.active());
  TEST_ASSERT_EQUAL_UINT32(300, r.ctl.secondsLeft(100));
  r.ctl.poll(101 + 299);
  TEST_ASSERT_TRUE(r.ctl.active());
  r.ctl.poll(101 + 300);
  TEST_ASSERT_FALSE(r.ctl.active());
  TEST_ASSERT_TRUE(r.ctl.reason() == WifiReason::SwitchedOffByItself);
}

void test_a_lost_connection_is_retried() {
  Rig r;
  r.ctl.request(WifiMode::Station, 0);
  r.wifi.finishConnecting(true);
  r.ctl.poll(2);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);
  r.wifi.stop();                                                    // the router goes off
  r.ctl.poll(10);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);          // a reading is not yet a lost link ...
  r.ctl.poll(10 + WifiController::kLinkGraceSeconds);               // ... but a link that stays gone is
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connecting);
  TEST_ASSERT_EQUAL_STRING("HomeNet", r.wifi.ssid().c_str());       // from the first network again
}

void test_a_lost_connection_starts_again_from_the_first_network() {
  Rig r;
  r.ctl.request(WifiMode::Station, 0);
  r.wifi.finishConnecting(false);
  r.ctl.poll(1);                                                    // the second network is tried ...
  r.wifi.finishConnecting(true);
  r.ctl.poll(2);                                                    // ... and connects
  TEST_ASSERT_EQUAL_STRING("SecondNet", r.wifi.ssid().c_str());
  r.wifi.stop();
  r.ctl.poll(3);
  r.ctl.poll(3 + WifiController::kLinkGraceSeconds);
  TEST_ASSERT_EQUAL_STRING("HomeNet", r.wifi.ssid().c_str());
}

// ---- a link that reads "not connected" for a moment (seen on the device, 2026-10-07) ----------------

namespace {

struct Linked : Rig {
  std::vector<std::string> lines;
  Linked() {
    ctl.setLog([this](const std::string& line) { lines.push_back(line); });
    ctl.request(WifiMode::Station, 0);
    wifi.finishConnecting(true);
    ctl.poll(1);
    lines.clear();  // the line of the connection itself; the tests below count what comes after it
  }
  bool said(const std::string& part) const {
    for (const std::string& l : lines) if (l.find(part) != std::string::npos) return true;
    return false;
  }
};

}  // namespace

void test_one_reading_that_is_not_connected_does_not_restart_the_network() {
  Linked r;
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);
  r.wifi.setLinkDetail("status 6, heap 41236 free, largest 20480");
  r.wifi.glitch();
  r.ctl.poll(10);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);          // the server keeps running
  TEST_ASSERT_EQUAL(1, r.wifi.stationStarts());                     // and the radio was not told to start again
  r.wifi.restoreLink();
  r.ctl.poll(11);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);
  TEST_ASSERT_EQUAL(1, r.wifi.stationStarts());
}

void test_a_link_that_stays_gone_longer_than_the_bound_is_reconnected() {
  Linked r;
  r.wifi.setLinkDetail("status 6, heap 41236 free, largest 20480");
  r.wifi.glitch();
  r.ctl.poll(10);
  r.ctl.poll(10 + WifiController::kLinkGraceSeconds - 1);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);          // one second short
  r.ctl.poll(10 + WifiController::kLinkGraceSeconds);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connecting);         // the connection starts again
  TEST_ASSERT_EQUAL(2, r.wifi.stationStarts());
  TEST_ASSERT_EQUAL_STRING("HomeNet", r.wifi.ssid().c_str());
  TEST_ASSERT_TRUE(r.said("Wi-Fi: link not connected (status 6, heap 41236 free, largest 20480); waiting 5 s before reconnecting"));
  TEST_ASSERT_TRUE(r.said("Wi-Fi: link still not connected after 5 s (status 6"));
  TEST_ASSERT_EQUAL(2, (int)r.lines.size());
}

void test_a_link_that_comes_back_inside_the_bound_logs_once_and_silently_resumes() {
  Linked r;
  r.wifi.glitch();
  r.ctl.poll(10);
  r.ctl.poll(12);
  r.wifi.restoreLink();
  r.ctl.poll(13);
  TEST_ASSERT_EQUAL(2, (int)r.lines.size());                        // the start and the end, nothing else
  TEST_ASSERT_TRUE(r.said("Wi-Fi: link not connected; waiting 5 s before reconnecting"));
  TEST_ASSERT_TRUE(r.said("Wi-Fi: link back after 3 s"));
  r.ctl.poll(60);
  TEST_ASSERT_EQUAL(2, (int)r.lines.size());
  // The grace period is over: a new glitch gets a full bound of its own.
  r.wifi.glitch();
  r.ctl.poll(70);
  r.ctl.poll(70 + WifiController::kLinkGraceSeconds - 1);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);
}

void test_a_flapping_link_does_not_fill_the_log() {
  Linked r;
  uint32_t t = 10;
  for (int i = 0; i < 10; ++i, t += 2) {
    r.wifi.glitch();
    r.ctl.poll(t);
    r.wifi.restoreLink();
    r.ctl.poll(t + 1);
  }
  // 3 glitches written (start and end each), the others left out.
  TEST_ASSERT_EQUAL(2 * (int)WifiController::kGlitchLogsPerMinute, (int)r.lines.size());
  r.wifi.glitch();
  r.ctl.poll(200);                                                  // the next minute says how many were left out
  TEST_ASSERT_TRUE(r.said("7 earlier ones not logged"));
}

void test_switching_off_in_the_grace_period_leaves_no_grace_behind() {
  Linked r;
  r.wifi.glitch();
  r.ctl.poll(10);
  r.ctl.request(WifiMode::Station, 12);                             // somebody starts again
  r.wifi.finishConnecting(true);
  r.ctl.poll(13);
  r.wifi.glitch();
  r.ctl.poll(14);
  r.ctl.poll(14 + WifiController::kLinkGraceSeconds - 1);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Connected);          // a new bound, not the old one
}

void test_an_access_point_does_not_have_a_grace_period() {
  // BoardWifi reports AccessPoint for as long as the mode is on, so there is no reading to wait out; a
  // state that is not AccessPoint is a real loss and stays so.
  Rig r;
  r.ctl.request(WifiMode::AccessPoint, 0);
  r.wifi.stop();
  r.ctl.poll(1);
  TEST_ASSERT_TRUE(r.ctl.reason() == WifiReason::AccessPointLost);
}

void test_an_access_point_failure_is_reported() {
  Rig r;
  r.wifi.failAccessPoint(true);
  TEST_ASSERT_FALSE(r.ctl.request(WifiMode::AccessPoint, 0));
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Failed);
  TEST_ASSERT_TRUE(r.ctl.reason() == WifiReason::AccessPointFailed);
  r.wifi.failAccessPoint(false);
  TEST_ASSERT_TRUE(r.ctl.request(WifiMode::AccessPoint, 1));        // a new request starts clean
  TEST_ASSERT_TRUE(r.ctl.reason() == WifiReason::None);
}

void test_requesting_off_stops() {
  Rig r;
  r.ctl.request(WifiMode::AccessPoint, 0);
  TEST_ASSERT_TRUE(r.ctl.request(WifiMode::Off, 1));
  TEST_ASSERT_FALSE(r.ctl.active());
  TEST_ASSERT_TRUE(r.wifi.state() == WifiState::Off);
  TEST_ASSERT_TRUE(r.ctl.mode() == WifiMode::Off);
}

// The access point is lost while it runs (the chip stops): reported, not silently kept.
void test_a_lost_access_point_is_reported() {
  Rig r;
  r.ctl.request(WifiMode::AccessPoint, 0);
  r.wifi.stop();
  r.ctl.poll(5);
  TEST_ASSERT_TRUE(r.ctl.phase() == WifiPhase::Failed);
  TEST_ASSERT_TRUE(r.ctl.reason() == WifiReason::AccessPointLost);
}

// Somebody who has just connected wants to use it: the idle time starts at the connection.
void test_the_idle_time_starts_when_the_station_has_connected() {
  Rig r;
  r.ctl.request(WifiMode::Station, 0);
  r.wifi.finishConnecting(true);
  r.ctl.poll(15);
  r.ctl.poll(15 + 5 * 60 - 1);
  TEST_ASSERT_TRUE(r.ctl.active());
  r.ctl.poll(15 + 5 * 60);
  TEST_ASSERT_FALSE(r.ctl.active());
}

// ---- what the log records about the link (seen 2026-12-22, D-86) ------------------------------------
// Answers of the page stalled, the router lost the phone, and the log held nothing about the link: no line at the
// connection, none from the radio, none when Wi-Fi switched itself off.

void test_the_connection_is_logged_once_with_the_link_detail() {
  Rig r;
  std::vector<std::string> lines;
  r.ctl.setLog([&lines](const std::string& line) { lines.push_back(line); });
  r.wifi.setLinkDetail("status 3, rssi -61 dBm, channel 6, ps none");
  r.ctl.request(WifiMode::Station, 0);
  r.ctl.poll(1);
  TEST_ASSERT_EQUAL(0, (int)lines.size());                          // still signing in
  r.wifi.finishConnecting(true);
  r.ctl.poll(2);
  r.ctl.poll(3);
  TEST_ASSERT_EQUAL(1, (int)lines.size());
  TEST_ASSERT_EQUAL_STRING("Wi-Fi: connected (status 3, rssi -61 dBm, channel 6, ps none)", lines[0].c_str());
}

void test_the_radios_own_reports_are_logged_in_order_in_every_phase() {
  Linked r;
  r.wifi.report("STA_DISCONNECTED reason 200 (BEACON_TIMEOUT), rssi -82");
  r.wifi.report("STA_LOST_IP");
  r.ctl.poll(5);
  TEST_ASSERT_EQUAL(2, (int)r.lines.size());
  TEST_ASSERT_EQUAL_STRING("Wi-Fi: event STA_DISCONNECTED reason 200 (BEACON_TIMEOUT), rssi -82", r.lines[0].c_str());
  TEST_ASSERT_EQUAL_STRING("Wi-Fi: event STA_LOST_IP", r.lines[1].c_str());
  r.ctl.poll(6);
  TEST_ASSERT_EQUAL(2, (int)r.lines.size());                        // each report once
  // After Wi-Fi is off: the sign-out that the switch-off causes arrives later and is still written.
  r.ctl.stop();
  r.wifi.report("STA_DISCONNECTED reason 8 (ASSOC_LEAVE), rssi -60");
  r.ctl.poll(7);
  TEST_ASSERT_TRUE(r.said("Wi-Fi: event STA_DISCONNECTED reason 8 (ASSOC_LEAVE)"));
}

void test_switching_itself_off_after_the_idle_time_is_logged() {
  Linked r;
  r.ctl.poll(1 + 5 * 60 - 1);
  TEST_ASSERT_EQUAL(0, (int)r.lines.size());
  r.ctl.poll(1 + 5 * 60);
  TEST_ASSERT_FALSE(r.ctl.active());
  TEST_ASSERT_EQUAL(1, (int)r.lines.size());
  TEST_ASSERT_EQUAL_STRING("Wi-Fi: switched itself off after 5 min without use", r.lines[0].c_str());
  // Switched off by hand: that is in the log already (CON-14), the controller adds nothing.
  Linked byHand;
  byHand.ctl.request(WifiMode::Off, 10);
  byHand.ctl.poll(11);
  TEST_ASSERT_EQUAL(0, (int)byHand.lines.size());
}

void test_the_link_detail_is_handed_out_for_other_log_lines() {
  Rig r;
  r.wifi.setLinkDetail("status 3, rssi -71 dBm");
  TEST_ASSERT_EQUAL_STRING("status 3, rssi -71 dBm", r.ctl.linkDetail().c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_settings_are_validated);
  RUN_TEST(test_wifi_is_off_until_someone_asks);
  RUN_TEST(test_station_connects);
  RUN_TEST(test_station_tries_the_next_network);
  RUN_TEST(test_station_without_networks_says_so);
  RUN_TEST(test_access_point_gets_a_random_password);
  RUN_TEST(test_the_password_is_padded);
  RUN_TEST(test_a_configured_password_is_used);
  RUN_TEST(test_the_password_is_forgotten_when_off);
  RUN_TEST(test_it_switches_itself_off_after_the_idle_time);
  RUN_TEST(test_activity_postpones_the_shutdown);
  RUN_TEST(test_an_activity_a_second_ahead_of_the_controllers_clock_keeps_wifi_on);
  RUN_TEST(test_a_lost_connection_is_retried);
  RUN_TEST(test_a_lost_connection_starts_again_from_the_first_network);
  RUN_TEST(test_one_reading_that_is_not_connected_does_not_restart_the_network);
  RUN_TEST(test_a_link_that_stays_gone_longer_than_the_bound_is_reconnected);
  RUN_TEST(test_a_link_that_comes_back_inside_the_bound_logs_once_and_silently_resumes);
  RUN_TEST(test_a_flapping_link_does_not_fill_the_log);
  RUN_TEST(test_switching_off_in_the_grace_period_leaves_no_grace_behind);
  RUN_TEST(test_an_access_point_does_not_have_a_grace_period);
  RUN_TEST(test_an_access_point_failure_is_reported);
  RUN_TEST(test_requesting_off_stops);
  RUN_TEST(test_a_lost_access_point_is_reported);
  RUN_TEST(test_the_idle_time_starts_when_the_station_has_connected);
  RUN_TEST(test_the_connection_is_logged_once_with_the_link_detail);
  RUN_TEST(test_the_radios_own_reports_are_logged_in_order_in_every_phase);
  RUN_TEST(test_switching_itself_off_after_the_idle_time_is_logged);
  RUN_TEST(test_the_link_detail_is_handed_out_for_other_log_lines);
  return UNITY_END();
}
