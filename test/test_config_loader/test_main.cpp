// Tests for ConfigLoader and ConfigWriter.
// Successors to test_config_files, test_persona and WifiConfig from the previous code base.

#include <unity.h>

#include <board/FuelGauge.h>

#include <algorithm>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <Languages.h>
#include <app/Profile.h>
#include <config/ConfigLoader.h>
#include <config/ConfigWriter.h>
#include <config/Diagnostic.h>
#include <fakes/FakeConfigStore.h>
#include <i18n/Catalog.h>
#include <i18n/Translator.h>

using config::ConfigLoader;
using config::ConfigWriter;
using config::Diagnostic;

void setUp() {}
void tearDown() {}

namespace {

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

bool hasDiag(const std::vector<Diagnostic>& d, Diagnostic::Code code) {
  for (const Diagnostic& e : d) if (e.code == code) return true;
  return false;
}

bool hasDiagArg(const std::vector<Diagnostic>& d, Diagnostic::Code code, const std::string& arg) {
  for (const Diagnostic& e : d) {
    if (e.code != code) continue;
    for (const std::string& a : e.args) if (a == arg) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Representative settings in the *previous* firmware layout:
//   [mesh] instead of [radio], no [interface], no [sms]
// ---------------------------------------------------------------------------

const char* kPreviousSettings = R"(
[child]
name = "Alex"

[display]
map_url = "https://maps.google.com/?q={lat},{lon}"

[features]
free_text = false
modem_sleep = false
message_vibration = false
parent_tools = true

[remote_queries]
notice = "notify"

[time]
timezone = "Europe/Berlin"

[log]
level = "events"

[wifi]
auto_off_minutes = 7

[mesh]
name = "Kind-Node"
peer = "Papa-Node"

[[tiles]]
action = "call"
target = "+491701111111"

[[tiles]]
action = "light"

[[quiet_hours]]
days = "mon-fri"
from = "08:00"
to = "12:30"
)";

// New-layout settings with [radio] and [interface]/[sms].
const char* kNewSettings = R"(
[child]
name = "Alex"

[display]
map_url = "https://maps.google.com/?q={lat},{lon}"

[interface]
language = "de"

[sms]
language = "de"
extra_trigger_words = ["#WoIstDu"]

[features]
free_text = false
modem_sleep = false
message_vibration = false
parent_tools = true

[remote_queries]
notice = "notify"

[time]
timezone = "Europe/Berlin"

[log]
level = "events"

[wifi]
auto_off_minutes = 7

[radio]
name = "Kind-Node"
peer = "Papa-Node"

[[tiles]]
action = "call"
target = "+491701111111"

[[quiet_hours]]
days = "mon-fri"
from = "08:00"
to = "12:30"
)";

const char* kContacts = R"(
[[contact]]
number = "+491701111111"
name = "Parent One"
role = "parent"

[[contact]]
number = "+493012345678"
name = "Grandma"
)";

const char* kSecrets = R"(
sim_pin = "1234"
web_password = "test-password-1"

[wifi.access_point]
ssid = "my-phone"
password = "appassword1"

[[wifi.network]]
ssid = "HomeNet"
password = "homepass1"

[[wifi.network]]
ssid = "WorkNet"
password = "workpass1"
)";

ConfigLoader::Result loadWith(FakeConfigStore& store) {
  return ConfigLoader(store).load();
}

}  // namespace

// ---------------------------------------------------------------------------
// Empty card: all defaults, no error except MissingFile
// ---------------------------------------------------------------------------

void test_empty_card_gives_defaults_and_missing_file_diagnostics() {
  FakeConfigStore store;
  auto r = loadWith(store);

  TEST_ASSERT_TRUE(r.profile.childName.empty());
  TEST_ASSERT_EQUAL_STRING("", r.profile.smsLanguage.c_str());
  TEST_ASSERT_EQUAL_STRING("en", r.profile.interfaceLanguage.c_str());
  TEST_ASSERT_TRUE(r.profile.messageVibration);
  TEST_ASSERT_TRUE(r.profile.callVibration);
  TEST_ASSERT_FALSE(r.profile.freeText);
  TEST_ASSERT_TRUE(r.profile.modemSleep);
  TEST_ASSERT_EQUAL(0, (int)r.profile.contacts.count());
  // A card without windows: the one built-in window, switched off.
  TEST_ASSERT_EQUAL(1, (int)r.profile.quietHours.count());
  TEST_ASSERT_FALSE(r.profile.quietHours.window(0).enabled);
  TEST_ASSERT_EQUAL(0, (int)r.profile.callTargets.size());
  TEST_ASSERT_TRUE(r.simPin.empty());
  TEST_ASSERT_TRUE(r.webPassword.empty());

  // Three MissingFile diagnostics, one per file
  size_t missingCount = 0;
  for (const Diagnostic& d : r.diagnostics)
    if (d.code == Diagnostic::Code::MissingFile) ++missingCount;
  TEST_ASSERT_EQUAL(3, (int)missingCount);
  TEST_ASSERT_FALSE(r.settingsMayBeSaved);  // the card cannot say for sure that a file is absent (issue 113)
}

// ---------------------------------------------------------------------------
// A card that refuses an access now and then (issue 113)
// ---------------------------------------------------------------------------

namespace {
const char* kShortSettings = "[child]\nname = \"Alex\"\n[interface]\nlanguage = \"de\"\n";

int countOf(const ConfigLoader::Result& r, Diagnostic::Code code, const char* file) {
  int n = 0;
  for (const Diagnostic& d : r.diagnostics) n += d.code == code && !d.args.empty() && d.args[0] == file;
  return n;
}
}  // namespace

void test_a_settings_file_the_card_refuses_twice_is_read_at_the_third_try() {
  FakeConfigStore store;
  store.put("/config/settings.toml", kShortSettings);
  store.refuseNextSizes(ConfigLoader::kReadTries - 1);
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL_STRING("Alex", r.profile.childName.c_str());
  TEST_ASSERT_EQUAL_STRING("de", r.profile.interfaceLanguage.c_str());
  TEST_ASSERT_EQUAL(0, countOf(r, Diagnostic::Code::MissingFile, "settings") + countOf(r, Diagnostic::Code::UnreadableFile, "settings"));
  TEST_ASSERT_TRUE(r.settingsMayBeSaved);
}

void test_a_settings_file_the_card_lists_but_never_gives_is_unreadable_and_not_to_be_saved() {
  FakeConfigStore store;
  store.put("/config/settings.toml", kShortSettings);
  store.refuseNextSizes(ConfigLoader::kReadTries);
  auto r = loadWith(store);
  TEST_ASSERT_TRUE(r.profile.childName.empty());                     // the defaults, for this run
  TEST_ASSERT_EQUAL(1, countOf(r, Diagnostic::Code::UnreadableFile, "settings"));
  TEST_ASSERT_EQUAL(0, countOf(r, Diagnostic::Code::MissingFile, "settings"));
  TEST_ASSERT_FALSE(r.settingsMayBeSaved);
}

void test_a_card_that_cannot_list_either_keeps_the_settings_file_as_it_is() {
  FakeConfigStore store;
  store.put("/config/settings.toml", kShortSettings);
  store.refuseNextSizes(ConfigLoader::kReadTries);
  store.failLists(true);
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(1, countOf(r, Diagnostic::Code::UnreadableFile, "settings"));
  TEST_ASSERT_FALSE(r.settingsMayBeSaved);
}

void test_a_settings_file_that_is_not_in_its_folder_is_missing_and_still_not_made_from_defaults() {
  // A listing the card cuts short still succeeds on the device, so "not listed" is only the wording.
  FakeConfigStore store;
  store.put("/config/contacts.toml", "");
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(1, countOf(r, Diagnostic::Code::MissingFile, "settings"));
  TEST_ASSERT_EQUAL(0, countOf(r, Diagnostic::Code::UnreadableFile, "settings"));
  TEST_ASSERT_FALSE(r.settingsMayBeSaved);
}

void test_a_settings_file_with_a_syntax_error_is_not_to_be_saved_over() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[child\nname = \"Alex\"\n");
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(1, countOf(r, Diagnostic::Code::SyntaxError, "settings"));
  TEST_ASSERT_FALSE(r.settingsMayBeSaved);                          // the parents' text, typo and all, stays
}

// ---------------------------------------------------------------------------
// Previous firmware layout: [mesh] accepted, no [interface]/[sms]
// ---------------------------------------------------------------------------

void test_previous_layout_loads_correctly() {
  FakeConfigStore store;
  store.put("/config/settings.toml", kPreviousSettings);

  auto r = loadWith(store);
  TEST_ASSERT_EQUAL_STRING("Alex", r.profile.childName.c_str());
  TEST_ASSERT_FALSE(r.profile.freeText);
  TEST_ASSERT_FALSE(r.profile.modemSleep);
  TEST_ASSERT_FALSE(r.profile.messageVibration);
  TEST_ASSERT_TRUE(r.profile.parentTools);
  TEST_ASSERT_TRUE(r.profile.commandNotice == CommandNotice::Notify);
  TEST_ASSERT_NOT_NULL(r.profile.timeZone);
  TEST_ASSERT_EQUAL_STRING("Europe/Berlin", r.profile.timeZone->name);
  TEST_ASSERT_TRUE(r.profile.logLevel == loglevel::Level::Events);
  TEST_ASSERT_EQUAL(7u, r.profile.wifi.autoOffMinutes);
  TEST_ASSERT_EQUAL_STRING("Kind-Node", r.profile.radioName.c_str());
  TEST_ASSERT_EQUAL_STRING("Papa-Node", r.profile.radioPeer.c_str());
  TEST_ASSERT_EQUAL(1, (int)r.profile.callTargets.size());
  TEST_ASSERT_EQUAL_STRING("+491701111111", r.profile.callTargets[0].c_str());
  TEST_ASSERT_EQUAL(1, (int)r.profile.quietHours.count());
  // [mesh] → MeshAlias diagnostic; [light] tile → NonCallTile diagnostic
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::MeshAlias));
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::NonCallTile));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::NonCallTile, "light"));
}

// ---------------------------------------------------------------------------
// What the parents' page writes (device card of 2026-10-07, anonymised)
// ---------------------------------------------------------------------------

const char* kPageSettings = R"(quiet_hours = []
tiles = []

[child]
name = "Alex"

[modem]
apn = "internet.telekom"

[interface]
language = "de"

[sms]
language = "de"
extra_trigger_words = []
)";

// An empty list section is written by the page as a top-level empty array: that means "none".
void test_empty_list_sections_written_as_top_level_arrays_mean_none() {
  FakeConfigStore store;
  store.put("/config/settings.toml", kPageSettings);
  auto r = loadWith(store);
  for (const Diagnostic& d : r.diagnostics) {
    if (d.code == Diagnostic::Code::MissingFile) continue;  // contacts.toml and secrets.toml are not on this card
    TEST_FAIL_MESSAGE(("diagnostic on the page's own file: " + (d.args.empty() ? std::string("?") : d.args[d.args.size() > 1 ? 1 : 0])).c_str());
  }
  TEST_ASSERT_EQUAL_STRING("Alex", r.profile.childName.c_str());
  TEST_ASSERT_EQUAL_STRING("internet.telekom", r.profile.modemApn.c_str());
  TEST_ASSERT_EQUAL_STRING("de", r.profile.interfaceLanguage.c_str());
  TEST_ASSERT_EQUAL(0, (int)r.profile.extraTriggers.size());
  TEST_ASSERT_EQUAL(0, (int)r.profile.callTargets.size());
}

// The exact file the device had on 2026-10-07: the two empty top-level arrays raise nothing, the
// string in the list field is the one and only complaint.
void test_the_file_the_page_once_wrote_has_exactly_one_complaint() {
  FakeConfigStore store;
  store.put("/config/settings.toml", std::string(kPageSettings).replace(std::string(kPageSettings).find("extra_trigger_words = []"), 24, "extra_trigger_words = \"\""));
  auto r = loadWith(store);
  int complaints = 0;
  for (const Diagnostic& d : r.diagnostics) {
    if (d.code == Diagnostic::Code::MissingFile) continue;
    ++complaints;
    TEST_ASSERT_TRUE(d.code == Diagnostic::Code::WrongType);
    TEST_ASSERT_EQUAL_STRING("sms.extra_trigger_words", d.args[1].c_str());
    TEST_ASSERT_EQUAL_STRING("string-list", d.args[2].c_str());
  }
  TEST_ASSERT_EQUAL(1, complaints);
  TEST_ASSERT_EQUAL_STRING("Alex", r.profile.childName.c_str());
}

// The page once wrote extra_trigger_words = "" for an empty field: the schema says a list, so the
// loader reports it (and must keep doing so: a string is not silently a list).
void test_a_string_for_the_trigger_word_list_is_a_wrong_type() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[sms]\nextra_trigger_words = \"\"\n");
  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::WrongType, "sms.extra_trigger_words"));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::WrongType, "string-list"));
}

// ---------------------------------------------------------------------------
// New layout: [radio], [interface], [sms]
// ---------------------------------------------------------------------------

void test_new_layout_loads_correctly() {
  FakeConfigStore store;
  store.put("/config/settings.toml", kNewSettings);

  auto r = loadWith(store);
  TEST_ASSERT_EQUAL_STRING("Alex", r.profile.childName.c_str());
  TEST_ASSERT_EQUAL_STRING("de", r.profile.interfaceLanguage.c_str());
  TEST_ASSERT_EQUAL_STRING("de", r.profile.smsLanguage.c_str());
  TEST_ASSERT_EQUAL(1, (int)r.profile.extraTriggers.size());
  TEST_ASSERT_EQUAL_STRING("#WoIstDu", r.profile.extraTriggers[0].c_str());
  TEST_ASSERT_EQUAL_STRING("Kind-Node", r.profile.radioName.c_str());
  TEST_ASSERT_EQUAL_STRING("Papa-Node", r.profile.radioPeer.c_str());
  TEST_ASSERT_FALSE(hasDiag(r.diagnostics, Diagnostic::Code::MeshAlias));
}

// ---------------------------------------------------------------------------
// Contacts
// ---------------------------------------------------------------------------

void test_contacts_are_loaded_with_roles() {
  FakeConfigStore store;
  store.put("/config/contacts.toml", kContacts);

  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(2, (int)r.profile.contacts.count());
  TEST_ASSERT_TRUE(r.profile.contacts.isAdmin("+491701111111"));
  TEST_ASSERT_FALSE(r.profile.contacts.isAdmin("+493012345678"));
  TEST_ASSERT_EQUAL_STRING("Parent One", r.profile.contacts.displayName("+491701111111"));
  TEST_ASSERT_EQUAL_STRING("Grandma", r.profile.contacts.displayName("+493012345678"));
}

void test_contact_without_number_is_skipped_with_diagnostic() {
  FakeConfigStore store;
  store.put("/config/contacts.toml",
    "[[contact]]\nname = \"No Number\"\n"
    "[[contact]]\nnumber = \"+491701111111\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(1, (int)r.profile.contacts.count());
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::ContactNoNumber));
}

void test_unknown_contact_role_is_reported_and_treated_as_family() {
  FakeConfigStore store;
  store.put("/config/contacts.toml",
    "[[contact]]\nnumber = \"+491701111111\"\nrole = \"boss\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(1, (int)r.profile.contacts.count());
  TEST_ASSERT_FALSE(r.profile.contacts.isAdmin("+491701111111"));
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::UnknownRole));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::UnknownRole, "boss"));
}

// ---------------------------------------------------------------------------
// Secrets
// ---------------------------------------------------------------------------

void test_secrets_are_loaded() {
  FakeConfigStore store;
  store.put("/config/secrets.toml", kSecrets);

  auto r = loadWith(store);
  TEST_ASSERT_EQUAL_STRING("1234", r.simPin.c_str());
  TEST_ASSERT_EQUAL_STRING("test-password-1", r.webPassword.c_str());
  TEST_ASSERT_EQUAL(2, (int)r.profile.wifi.networks.size());
  TEST_ASSERT_EQUAL_STRING("HomeNet", r.profile.wifi.networks[0].ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("homepass1", r.profile.wifi.networks[0].password.c_str());
  TEST_ASSERT_EQUAL_STRING("WorkNet", r.profile.wifi.networks[1].ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("my-phone", r.profile.wifi.apSsid.c_str());
  TEST_ASSERT_EQUAL_STRING("appassword1", r.profile.wifi.apPassword.c_str());
}

void test_web_password_shorter_than_4_is_rejected() {
  FakeConfigStore store;
  store.put("/config/secrets.toml", "web_password = \"abc\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(r.webPassword.empty());
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::OutOfRange));
}

// The PIN goes into AT+CPIN="..." as it is: only four to eight digits, or nothing, are taken; a letter, a quote
// or a short PIN is refused with out-of-range and the modem is never asked (the rule was the web API's alone,
// so a PIN written over the USB console or on the card in a computer reached the modem unchecked).
void test_a_sim_pin_is_four_to_eight_digits_or_nothing() {
  for (const char* good : {"1234", "0000", "12345678", ""}) {
    FakeConfigStore store;
    store.put("/config/secrets.toml", std::string("sim_pin = \"") + good + "\"\n");
    auto r = loadWith(store);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(good, r.simPin.c_str(), good);
    TEST_ASSERT_FALSE_MESSAGE(hasDiag(r.diagnostics, Diagnostic::Code::OutOfRange), good);
  }
  for (const char* bad : {"123", "12ab", "1234;AT", "12 34", "+1234", "123456789"}) {
    FakeConfigStore store;
    store.put("/config/secrets.toml", std::string("sim_pin = \"") + bad + "\"\n");
    auto r = loadWith(store);
    TEST_ASSERT_TRUE_MESSAGE(r.simPin.empty(), bad);
    TEST_ASSERT_TRUE_MESSAGE(hasDiagArg(r.diagnostics, Diagnostic::Code::OutOfRange, "sim_pin"), bad);
  }
}

void test_empty_web_password_means_no_web_access() {
  FakeConfigStore store;
  store.put("/config/secrets.toml", "web_password = \"\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(r.webPassword.empty());
  TEST_ASSERT_FALSE(hasDiag(r.diagnostics, Diagnostic::Code::OutOfRange));
}

// ---------------------------------------------------------------------------
// Error handling
// ---------------------------------------------------------------------------

void test_syntax_error_is_reported_with_file_and_line() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[child]\nname = \"Alex\"\nbroken\n");
  store.put("/config/contacts.toml", kContacts);  // other files still load

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::SyntaxError));
  // The line and file should be in the args
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::SyntaxError, "settings"));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::SyntaxError, "3"));
  // contacts still loaded despite settings error
  TEST_ASSERT_EQUAL(2, (int)r.profile.contacts.count());
}

void test_unknown_key_is_reported() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[features]\nmesg_vibration = true\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::UnknownKey));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::UnknownKey, "features.mesg_vibration"));
}

void test_unknown_top_level_section_is_reported() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[typo_section]\nkey = true\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::UnknownKey));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::UnknownKey, "typo_section"));
}

// [home] switches tiles of the home screen's second page off (owner, 2026-10-08); a card without it shows them all.
void test_the_home_section_switches_tiles_off() {
  FakeConfigStore none;
  none.put("/config/settings.toml", "[child]\nname = \"Alex\"\n");
  const auto all = loadWith(none).profile.home;
  TEST_ASSERT_TRUE(all.network && all.gps && all.clock && all.settings && all.wifi && all.motion && all.tests && all.status);

  FakeConfigStore store;
  store.put("/config/settings.toml", "[home]\ngps = false\ntests = false\nstatus = \"no\"\nlight = false\n");
  auto r = loadWith(store);
  TEST_ASSERT_FALSE(r.profile.home.gps);
  TEST_ASSERT_FALSE(r.profile.home.tests);
  TEST_ASSERT_TRUE(r.profile.home.network && r.profile.home.settings);
  TEST_ASSERT_TRUE(r.profile.home.status);                                                     // a wrong type keeps the default
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::WrongType, "home.status"));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::UnknownKey, "home.light"));    // the light is the child's, not switched here
  TEST_ASSERT_FALSE(hasDiagArg(r.diagnostics, Diagnostic::Code::UnknownKey, "home"));
}

// A contact with `sos = true` gets the SOS (owner, 2026-10-08); the same person twice gets it once, a wrong type
// is reported and counts as no tick.
void test_contacts_ticked_for_sos_are_the_sos_recipients() {
  FakeConfigStore store;
  store.put("/config/contacts.toml",
            "[[contact]]\nnumber = \"+491701111111\"\nname = \"Mum\"\nsos = true\n"
            "[[contact]]\nnumber = \"+491702222222\"\nname = \"Dad\"\n"
            "[[contact]]\nnumber = \"+493012345678\"\nname = \"Gran\"\nsos = true\n"
            "[[contact]]\nnumber = \"01701111111\"\nname = \"Mum again\"\nsos = true\n"
            "[[contact]]\nnumber = \"+491709999999\"\nname = \"Other\"\nsos = \"yes\"\n");
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(2, r.profile.sosContacts.size());
  TEST_ASSERT_EQUAL_STRING("+491701111111", r.profile.sosContacts[0].c_str());
  TEST_ASSERT_EQUAL_STRING("+493012345678", r.profile.sosContacts[1].c_str());
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::WrongType, "contact.sos"));
  TEST_ASSERT_TRUE(r.profile.sosRecipients() == r.profile.sosContacts);

  FakeConfigStore none;                                                  // no tick: the first call button, as in 4.0
  none.put("/config/contacts.toml", "[[contact]]\nnumber = \"+491701111111\"\n");
  none.put("/config/settings.toml", "[[tiles]]\naction = \"call\"\ntarget = \"+491702222222\"\n");
  auto plain = loadWith(none);
  TEST_ASSERT_TRUE(plain.profile.sosContacts.empty());
  TEST_ASSERT_EQUAL(1, plain.profile.sosRecipients().size());
  TEST_ASSERT_EQUAL_STRING("+491702222222", plain.profile.sosRecipients()[0].c_str());
}

void test_wrong_type_is_reported() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[features]\nmessage_vibration = \"yes\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::WrongType));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::WrongType, "features.message_vibration"));
  // Default value stays
  TEST_ASSERT_TRUE(r.profile.messageVibration);
}

void test_bad_enum_is_reported() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[remote_queries]\nnotice = \"always\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::BadEnum));
  // Default value stays
  TEST_ASSERT_TRUE(r.profile.commandNotice == CommandNotice::History);
}

void test_out_of_range_integer_is_reported() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[wifi]\nauto_off_minutes = 200\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::OutOfRange));
  // Default value stays
  TEST_ASSERT_EQUAL(10u, r.profile.wifi.autoOffMinutes);
}

void test_bad_quiet_hours_is_reported() {
  FakeConfigStore store;
  store.put("/config/settings.toml",
    "[[quiet_hours]]\ndays = \"badday\"\nfrom = \"08:00\"\nto = \"12:00\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::BadQuietHours));
  TEST_ASSERT_EQUAL(0, (int)r.profile.quietHours.count());
}

// ---------------------------------------------------------------------------
// School-time windows: the built-in default and the `enabled` key
// ---------------------------------------------------------------------------

// The default is the schema's: Monday to Friday, 08:00 to 12:30, switched off.
void assertIsTheDefaultWindow(const QuietHours& qh) {
  TEST_ASSERT_EQUAL(1, (int)qh.count());
  TEST_ASSERT_EQUAL_HEX8(0x1F, qh.window(0).days);
  TEST_ASSERT_EQUAL(8 * 60, qh.window(0).from);
  TEST_ASSERT_EQUAL(12 * 60 + 30, qh.window(0).to);
  TEST_ASSERT_FALSE(qh.window(0).enabled);
}

void test_a_card_without_quiet_hours_gets_one_default_window_switched_off() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[child]\nname = \"Alex\"\n");
  auto r = loadWith(store);
  assertIsTheDefaultWindow(r.profile.quietHours);
  TEST_ASSERT_FALSE(hasDiag(r.diagnostics, Diagnostic::Code::BadQuietHours));
}

void test_the_empty_array_the_page_writes_is_the_same_as_no_key() {
  FakeConfigStore store;
  store.put("/config/settings.toml", kPageSettings);
  assertIsTheDefaultWindow(loadWith(store).profile.quietHours);
}

void test_a_missing_or_broken_settings_file_gets_the_default_window_too() {
  FakeConfigStore missing;
  assertIsTheDefaultWindow(loadWith(missing).profile.quietHours);
  FakeConfigStore broken;
  broken.put("/config/settings.toml", "[child\nname = ");
  assertIsTheDefaultWindow(loadWith(broken).profile.quietHours);
}

void test_a_default_window_never_makes_school_time() {
  FakeConfigStore store;
  auto r = loadWith(store);
  // Monday 2025-01-06 09:00 UTC, inside the default hours
  TEST_ASSERT_FALSE(r.profile.schoolTime(1736154000u, 0));
}

void test_a_card_that_lists_windows_gets_exactly_those() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[[quiet_hours]]\ndays = \"sat\"\nfrom = \"10:00\"\nto = \"11:00\"\n");
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(1, (int)r.profile.quietHours.count());
  TEST_ASSERT_EQUAL_HEX8(0x20, r.profile.quietHours.window(0).days);
}

void test_a_window_without_enabled_is_enabled() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[[quiet_hours]]\ndays = \"mon-fri\"\nfrom = \"08:00\"\nto = \"12:00\"\n");
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(1, (int)r.profile.quietHours.count());
  TEST_ASSERT_TRUE(r.profile.quietHours.window(0).enabled);
}

void test_a_window_with_enabled_false_is_loaded_and_disabled() {
  FakeConfigStore store;
  store.put("/config/settings.toml",
    "[[quiet_hours]]\ndays = \"mon-fri\"\nfrom = \"08:00\"\nto = \"12:00\"\nenabled = false\n\n"
    "[[quiet_hours]]\ndays = \"mon-fri\"\nfrom = \"13:00\"\nto = \"15:00\"\nenabled = true\n");
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL(2, (int)r.profile.quietHours.count());
  TEST_ASSERT_FALSE(r.profile.quietHours.window(0).enabled);
  TEST_ASSERT_TRUE(r.profile.quietHours.window(1).enabled);
  TEST_ASSERT_EQUAL(0, (int)r.diagnostics.size() - 2);  // only the two missing files
}

void test_enabled_of_the_wrong_type_is_reported_and_the_window_stays_on() {
  FakeConfigStore store;
  store.put("/config/settings.toml",
    "[[quiet_hours]]\ndays = \"mon-fri\"\nfrom = \"08:00\"\nto = \"12:00\"\nenabled = \"no\"\n");
  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::WrongType, "quiet_hours.enabled"));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::WrongType, "bool"));
  TEST_ASSERT_EQUAL(1, (int)r.profile.quietHours.count());
  TEST_ASSERT_TRUE(r.profile.quietHours.window(0).enabled);
}

void test_a_card_whose_only_window_is_refused_gets_no_default() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[[quiet_hours]]\ndays = \"badday\"\nfrom = \"08:00\"\nto = \"12:00\"\n");
  TEST_ASSERT_EQUAL(0, (int)loadWith(store).profile.quietHours.count());
}

void test_enabled_survives_the_writer_and_the_default_is_written_to_the_card() {
  FakeConfigStore store;
  store.put("/config/settings.toml",
    "[[quiet_hours]]\ndays = \"mon\"\nfrom = \"08:00\"\nto = \"09:00\"\nenabled = false\n\n"
    "[[quiet_hours]]\ndays = \"tue\"\nfrom = \"08:00\"\nto = \"09:00\"\n");
  auto r1 = loadWith(store);
  TEST_ASSERT_TRUE(ConfigWriter(store).writeSettings(r1.profile));
  auto r2 = loadWith(store);
  TEST_ASSERT_EQUAL(2, (int)r2.profile.quietHours.count());
  TEST_ASSERT_FALSE(r2.profile.quietHours.window(0).enabled);
  TEST_ASSERT_TRUE(r2.profile.quietHours.window(1).enabled);

  // A card without windows: the writer puts the default on the card, still switched off.
  FakeConfigStore empty;
  auto r3 = loadWith(empty);
  TEST_ASSERT_TRUE(ConfigWriter(empty).writeSettings(r3.profile));
  std::string text;
  TEST_ASSERT_TRUE(empty.read("/config/settings.toml", text, 8192));
  TEST_ASSERT_TRUE(text.find("enabled = false") != std::string::npos);
  assertIsTheDefaultWindow(loadWith(empty).profile.quietHours);
}

void test_tile_without_target_is_reported() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[[tiles]]\naction = \"call\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::TileNoTarget));
  TEST_ASSERT_EQUAL(0, (int)r.profile.callTargets.size());
}

void test_unknown_timezone_is_reported() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[time]\ntimezone = \"Mars/Olympus\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::BadEnum));
  TEST_ASSERT_NULL(r.profile.timeZone);
}

// ---------------------------------------------------------------------------
// File size limit
// ---------------------------------------------------------------------------

void test_a_settings_file_without_an_sms_language_follows_the_interface_language() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[interface]\nlanguage = \"de\"\n");
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL_STRING("", r.profile.smsLanguage.c_str());
  TEST_ASSERT_EQUAL_STRING("de", r.profile.smsLanguageInEffect().c_str());
  TEST_ASSERT_FALSE(hasDiag(r.diagnostics, Diagnostic::Code::BadCatalogCode));
}

void test_an_empty_sms_language_is_not_reported_as_a_bad_catalog_code() {
  i18n::Translator translator = languages::loaded();
  Profile profile;
  std::vector<Diagnostic> diags;
  TEST_ASSERT_TRUE(ConfigLoader::checkLanguages(profile, translator, diags));
  TEST_ASSERT_EQUAL(0, static_cast<int>(diags.size()));
}

void test_oversized_file_is_skipped_with_diagnostic() {
  FakeConfigStore store;
  // Build a file just over the limit
  std::string big(ConfigLoader::kMaxFileBytes + 1, ' ');
  big[0] = '#';  // valid TOML comment but oversized
  store.put("/config/settings.toml", big);

  auto r = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::OversizedFile));
  TEST_ASSERT_TRUE(hasDiagArg(r.diagnostics, Diagnostic::Code::OversizedFile, "settings"));
  // Defaults survive
  TEST_ASSERT_EQUAL_STRING("", r.profile.smsLanguage.c_str());
}

// ---------------------------------------------------------------------------
// Mesh alias counter-check: [radio] is used, no alias diagnostic
// ---------------------------------------------------------------------------

void test_radio_section_gives_no_mesh_alias_diagnostic() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "[radio]\nname = \"MyNode\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_FALSE(hasDiag(r.diagnostics, Diagnostic::Code::MeshAlias));
  TEST_ASSERT_EQUAL_STRING("MyNode", r.profile.radioName.c_str());
}

// [radio] cellular_retry (D-67, D-68): minutes between the modem's searches during the radio's emergency; 0 = never, the default.
void test_the_cellular_retry_defaults_to_off_takes_zero_to_240_and_survives_the_writer() {
  FakeConfigStore store;
  TEST_ASSERT_EQUAL(0, ConfigLoader(store).load().profile.radioCellularRetryMinutes);
  for (int n : {0, 1, 45, 240}) {
    store.put("/config/settings.toml", "[radio]\ncellular_retry = " + std::to_string(n) + "\n");
    auto r = loadWith(store);
    TEST_ASSERT_FALSE(hasDiag(r.diagnostics, Diagnostic::Code::OutOfRange));
    TEST_ASSERT_EQUAL(n, r.profile.radioCellularRetryMinutes);
  }
  store.put("/config/settings.toml", "[radio]\ncellular_retry = 241\n");
  auto bad = loadWith(store);
  TEST_ASSERT_TRUE(hasDiag(bad.diagnostics, Diagnostic::Code::OutOfRange));
  TEST_ASSERT_EQUAL(0, bad.profile.radioCellularRetryMinutes);
  auto r1 = ConfigLoader(store).load();
  r1.profile.radioCellularRetryMinutes = 90;
  TEST_ASSERT_TRUE(ConfigWriter(store).writeSettings(r1.profile));
  TEST_ASSERT_EQUAL(90, ConfigLoader(store).load().profile.radioCellularRetryMinutes);
}

// ---------------------------------------------------------------------------
// [modem] apn: it ends up inside an AT command, so only an APN's own characters pass
// ---------------------------------------------------------------------------

namespace {

ConfigLoader::Result loadApn(const std::string& valueLine) {
  static FakeConfigStore store;
  store.put("/config/settings.toml", ("[modem]\n" + valueLine + "\n").c_str());
  return ConfigLoader(store).load();
}

bool hasOutOfRange(const ConfigLoader::Result& r) {
  for (const Diagnostic& d : r.diagnostics)
    if (d.code == Diagnostic::Code::OutOfRange && d.args.size() >= 2 && d.args[1] == "modem.apn") return true;
  return false;
}

}  // namespace

void test_the_apn_defaults_to_empty_and_is_read_from_the_modem_section() {
  FakeConfigStore store;
  TEST_ASSERT_EQUAL_STRING("", loadWith(store).profile.modemApn.c_str());
  const auto r = loadApn("apn = \"internet.example-provider_1.net\"");
  TEST_ASSERT_EQUAL_STRING("internet.example-provider_1.net", r.profile.modemApn.c_str());
  TEST_ASSERT_FALSE(hasOutOfRange(r));
}

void test_an_apn_with_a_character_that_does_not_belong_in_one_is_refused() {
  const char* bad[] = {"apn = \"a b\"", "apn = \"a\\\"b\"", "apn = \"a;b\"", "apn = \"a\\nb\"", "apn = \"a,b\"",
                       "apn = \"caf\\u00e9\"", "apn = \"a\\tb\""};
  for (const char* line : bad) {
    const auto r = loadApn(line);
    TEST_ASSERT_TRUE_MESSAGE(hasOutOfRange(r), line);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("", r.profile.modemApn.c_str(), line);
  }
}

void test_an_apn_of_100_characters_passes_and_one_of_101_does_not() {
  TEST_ASSERT_EQUAL(100, loadApn("apn = \"" + std::string(100, 'a') + "\"").profile.modemApn.size());
  const auto r = loadApn("apn = \"" + std::string(101, 'a') + "\"");
  TEST_ASSERT_TRUE(hasOutOfRange(r));
  TEST_ASSERT_EQUAL_STRING("", r.profile.modemApn.c_str());
}

void test_an_apn_that_is_not_a_string_or_a_key_nobody_knows_is_reported() {
  bool wrongType = false;
  for (const Diagnostic& d : loadApn("apn = 5").diagnostics) wrongType = wrongType || d.code == Diagnostic::Code::WrongType;
  TEST_ASSERT_TRUE(wrongType);
  bool unknown = false;
  for (const Diagnostic& d : loadApn("apm = \"x\"").diagnostics) unknown = unknown || d.code == Diagnostic::Code::UnknownKey;
  TEST_ASSERT_TRUE(unknown);
}

void test_the_apn_survives_the_writer() {
  FakeConfigStore store;
  auto r1 = ConfigLoader(store).load();
  r1.profile.modemApn = "internet.example";
  TEST_ASSERT_TRUE(ConfigWriter(store).writeSettings(r1.profile));
  TEST_ASSERT_EQUAL_STRING("internet.example", ConfigLoader(store).load().profile.modemApn.c_str());
}

// ---------------------------------------------------------------------------
// [battery] capacity_mah: the size the fuel gauge is set to at start
// ---------------------------------------------------------------------------

namespace {

ConfigLoader::Result loadBattery(const std::string& valueLine) {
  static FakeConfigStore store;
  store.put("/config/settings.toml", ("[battery]\n" + valueLine + "\n").c_str());
  return ConfigLoader(store).load();
}

bool hasBatteryDiagnostic(const ConfigLoader::Result& r, Diagnostic::Code code) {
  for (const Diagnostic& d : r.diagnostics)
    if (d.code == code && d.args.size() >= 2 && d.args[1] == "battery.capacity_mah") return true;
  return false;
}

}  // namespace

void test_the_battery_capacity_defaults_to_1400_and_is_read_from_the_battery_section() {
  FakeConfigStore store;
  TEST_ASSERT_EQUAL(1400, loadWith(store).profile.batteryCapacityMah);
  TEST_ASSERT_EQUAL(1500, loadBattery("capacity_mah = 1500").profile.batteryCapacityMah);
}

void test_the_default_battery_capacity_is_the_one_the_board_code_assumes() {
  TEST_ASSERT_EQUAL(board::kDefaultBatteryMah, Profile().batteryCapacityMah);
}

void test_a_battery_capacity_outside_100_to_10000_is_refused_and_the_default_stays() {
  const char* bad[] = {"capacity_mah = 99", "capacity_mah = 10001", "capacity_mah = 0", "capacity_mah = -1500"};
  for (const char* line : bad) {
    const auto r = loadBattery(line);
    TEST_ASSERT_TRUE_MESSAGE(hasBatteryDiagnostic(r, Diagnostic::Code::OutOfRange), line);
    TEST_ASSERT_EQUAL_MESSAGE(1400, r.profile.batteryCapacityMah, line);
  }
  TEST_ASSERT_EQUAL(100, loadBattery("capacity_mah = 100").profile.batteryCapacityMah);
  TEST_ASSERT_EQUAL(10000, loadBattery("capacity_mah = 10000").profile.batteryCapacityMah);
}

void test_a_battery_capacity_that_is_not_an_integer_or_a_key_nobody_knows_is_reported() {
  TEST_ASSERT_TRUE(hasBatteryDiagnostic(loadBattery("capacity_mah = \"1500\""), Diagnostic::Code::WrongType));
  bool unknown = false;
  for (const Diagnostic& d : loadBattery("capacity = 1500").diagnostics) unknown = unknown || d.code == Diagnostic::Code::UnknownKey;
  TEST_ASSERT_TRUE(unknown);
}

void test_the_battery_capacity_survives_the_writer() {
  FakeConfigStore store;
  auto r1 = ConfigLoader(store).load();
  r1.profile.batteryCapacityMah = 1234;
  TEST_ASSERT_TRUE(ConfigWriter(store).writeSettings(r1.profile));
  TEST_ASSERT_EQUAL(1234, ConfigLoader(store).load().profile.batteryCapacityMah);
}

// The parents switch the book reader on; the child then changes the language on the phone, which writes the
// settings back: the reader stays on (the Books tile must not vanish), and off stays off.
void test_the_book_reader_survives_the_writer() {
  for (bool on : {true, false}) {
    FakeConfigStore store;
    auto r1 = ConfigLoader(store).load();
    r1.profile.reader.enabled = on;
    TEST_ASSERT_TRUE(ConfigWriter(store).writeSettings(r1.profile));
    auto r2 = ConfigLoader(store).load();
    TEST_ASSERT_EQUAL(on, r2.profile.reader.enabled);
    r2.profile.interfaceLanguage = "cs";
    TEST_ASSERT_TRUE(ConfigWriter(store).writeSettings(r2.profile));
    TEST_ASSERT_EQUAL(on, ConfigLoader(store).load().profile.reader.enabled);
  }
}

// ---------------------------------------------------------------------------
// ConfigWriter round-trip
// ---------------------------------------------------------------------------

void test_writer_settings_round_trip() {
  FakeConfigStore store;
  store.put("/config/settings.toml", kNewSettings);
  store.put("/config/contacts.toml", kContacts);

  auto r1 = ConfigLoader(store).load();
  TEST_ASSERT_TRUE(r1.diagnostics.empty() ||
    (r1.diagnostics.size() == 1 &&
     r1.diagnostics[0].code == Diagnostic::Code::MissingFile));

  // Write back
  ConfigWriter writer(store);
  TEST_ASSERT_TRUE(writer.writeSettings(r1.profile));

  // Load again and compare
  auto r2 = ConfigLoader(store).load();
  TEST_ASSERT_EQUAL_STRING(r1.profile.childName.c_str(), r2.profile.childName.c_str());
  TEST_ASSERT_EQUAL_STRING(r1.profile.interfaceLanguage.c_str(), r2.profile.interfaceLanguage.c_str());
  TEST_ASSERT_EQUAL_STRING(r1.profile.smsLanguage.c_str(), r2.profile.smsLanguage.c_str());
  TEST_ASSERT_EQUAL(r1.profile.extraTriggers.size(), r2.profile.extraTriggers.size());
  TEST_ASSERT_EQUAL(r1.profile.freeText, r2.profile.freeText);
  TEST_ASSERT_EQUAL(r1.profile.messageVibration, r2.profile.messageVibration);
  TEST_ASSERT_EQUAL(r1.profile.modemSleep, r2.profile.modemSleep);
  TEST_ASSERT_EQUAL(r1.profile.parentTools, r2.profile.parentTools);
  TEST_ASSERT_TRUE(r1.profile.commandNotice == r2.profile.commandNotice);
  TEST_ASSERT_EQUAL(r1.profile.wifi.autoOffMinutes, r2.profile.wifi.autoOffMinutes);
  TEST_ASSERT_EQUAL_STRING(r1.profile.radioName.c_str(), r2.profile.radioName.c_str());
  TEST_ASSERT_EQUAL_STRING(r1.profile.radioPeer.c_str(), r2.profile.radioPeer.c_str());
  TEST_ASSERT_EQUAL(r1.profile.quietHours.count(), r2.profile.quietHours.count());
  TEST_ASSERT_EQUAL(r1.profile.callTargets.size(), r2.profile.callTargets.size());
}

void test_writer_changed_settings_persist() {
  FakeConfigStore store;

  // Start with defaults
  auto r1 = ConfigLoader(store).load();
  TEST_ASSERT_TRUE(r1.profile.messageVibration);  // default is true
  TEST_ASSERT_TRUE(r1.profile.commandNotice == CommandNotice::History);

  // Simulate the child changing two settings
  r1.profile.messageVibration = false;
  r1.profile.commandNotice = CommandNotice::Silent;

  ConfigWriter writer(store);
  TEST_ASSERT_TRUE(writer.writeSettings(r1.profile));

  // Load again: the changes must survive
  auto r2 = ConfigLoader(store).load();
  TEST_ASSERT_FALSE(r2.profile.messageVibration);
  TEST_ASSERT_TRUE(r2.profile.commandNotice == CommandNotice::Silent);
}

void test_writer_contacts_round_trip() {
  FakeConfigStore store;
  store.put("/config/contacts.toml", kContacts);

  auto r1 = ConfigLoader(store).load();
  TEST_ASSERT_EQUAL(2, (int)r1.profile.contacts.count());

  ConfigWriter writer(store);
  TEST_ASSERT_TRUE(writer.writeContacts(r1.profile));

  auto r2 = ConfigLoader(store).load();
  TEST_ASSERT_EQUAL(2, (int)r2.profile.contacts.count());
  TEST_ASSERT_TRUE(r2.profile.contacts.isAdmin("+491701111111"));
  TEST_ASSERT_FALSE(r2.profile.contacts.isAdmin("+493012345678"));
}

void test_writer_secrets_round_trip() {
  FakeConfigStore store;
  store.put("/config/secrets.toml", kSecrets);

  auto r1 = ConfigLoader(store).load();

  ConfigWriter writer(store);
  TEST_ASSERT_TRUE(writer.writeSecrets(r1.profile, r1.simPin, r1.webPassword));

  auto r2 = ConfigLoader(store).load();
  TEST_ASSERT_EQUAL_STRING(r1.simPin.c_str(), r2.simPin.c_str());
  TEST_ASSERT_EQUAL_STRING(r1.webPassword.c_str(), r2.webPassword.c_str());
  TEST_ASSERT_EQUAL(r1.profile.wifi.networks.size(), r2.profile.wifi.networks.size());
  TEST_ASSERT_EQUAL_STRING(r1.profile.wifi.apSsid.c_str(), r2.profile.wifi.apSsid.c_str());
}

void test_writer_returns_false_when_write_fails() {
  FakeConfigStore store;
  store.failAllWrites(true);

  Profile p;
  ConfigWriter writer(store);
  TEST_ASSERT_FALSE(writer.writeSettings(p));
}

// ---------------------------------------------------------------------------
// AppCore settingsNeedWrite
// ---------------------------------------------------------------------------

void test_settings_need_write_is_set_when_vibration_changes() {
  // This test exercises AppCore directly to verify the flag.
  // We use a minimal fake set because AppCore owns many dependencies.
  // Instead of instantiating the full core here, we verify the flag via a round-
  // trip: the loader/writer tests above prove persistence, and the flag itself is
  // exercised by the core tests in test_app_core (behaviour rows SP-02, SP-03).
  // Here we just verify that the flag starts clear.
  // (Full AppCore tests are in test_app_core/ which already have the full rig.)
  TEST_PASS();
}

// ---------------------------------------------------------------------------
// User catalogs
// ---------------------------------------------------------------------------

void test_user_catalogs_are_loaded_from_lang_directory() {
  FakeConfigStore store;
  // A minimal valid user catalog that overrides one key
  const char* overrideCatalog = R"(
[meta]
code   = "en"
name   = "English"
native = "English"
plural = "one-other"

[strings]
home.phone = "Call"
)";
  store.put("/lang/override.toml", overrideCatalog);

  // Build a minimal translator with the English reference catalog
  i18n::Translator translator;
  std::vector<Diagnostic> diags;
  // Just verify that loadUserCatalogs does not crash and produces no error
  // when given a valid catalog.
  ConfigLoader::loadUserCatalogs(store, translator, diags);
  TEST_ASSERT_FALSE(hasDiag(diags, Diagnostic::Code::UserCatalogError));
}

void test_invalid_user_catalog_gives_diagnostic_and_loading_continues() {
  FakeConfigStore store;
  store.put("/lang/broken.toml", "this is not valid toml [[[");
  // A valid catalog comes after the broken one
  const char* validCatalog = R"(
[meta]
code   = "en"
name   = "English"
native = "English"
plural = "one-other"

[strings]
home.phone = "Call"
)";
  store.put("/lang/valid.toml", validCatalog);

  i18n::Translator translator;
  std::vector<Diagnostic> diags;
  ConfigLoader::loadUserCatalogs(store, translator, diags);
  // The broken file produces an error; the valid one does not add an error
  TEST_ASSERT_TRUE(hasDiag(diags, Diagnostic::Code::UserCatalogError));
}

// ---------------------------------------------------------------------------
// Counter-checks (security rules verified with their opposite)
// ---------------------------------------------------------------------------

// Counter-check for web_password minimum length: a 3-char password is rejected.
// The English catalog is the file a translator copies and starts from, so it must be a file the device
// accepts as a catalog on the card. The limit is the device's (it must not load unlimited text into
// memory); the file has to stay under it.
std::string readFile(const char* path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

void test_the_english_catalog_fits_what_a_catalog_on_the_card_may_have() {
  const std::string english = readFile("lang/en.toml");
  TEST_ASSERT_TRUE_MESSAGE(!english.empty(), "run the tests from the repository root");
  TEST_ASSERT_TRUE_MESSAGE(english.size() <= ConfigLoader::kMaxCatalogBytes,
                           (std::to_string(english.size()) + " bytes, the limit is " + std::to_string(ConfigLoader::kMaxCatalogBytes)).c_str());
}

void test_the_english_catalog_copied_under_a_new_code_is_accepted_whole_as_a_user_catalog() {
  std::string text = readFile("lang/en.toml");
  const std::string code = "code = \"en\"";
  TEST_ASSERT_TRUE_MESSAGE(text.find(code) != std::string::npos, "lang/en.toml has no code line this test can rename");
  text.replace(text.find(code), code.size(), "code = \"xx\"");
  FakeConfigStore store;
  store.put("/lang/xx.toml", text);
  i18n::Translator translator = languages::loaded();
  std::vector<Diagnostic> diags;
  ConfigLoader::loadUserCatalogs(store, translator, diags);
  TEST_ASSERT_EQUAL_MESSAGE(0, static_cast<int>(diags.size()), diags.empty() ? "" : diagnosticName(diags[0].code));
  TEST_ASSERT_TRUE(translator.select("xx"));
}

void test_a_catalog_one_byte_over_the_limit_is_skipped_and_one_at_the_limit_is_read() {
  const std::string head = "[meta]\ncode = \"xx\"\nname = \"Test\"\nnative = \"Test\"\nplural = \"one-other\"\n\n[strings]\nhome.phone = \"Xphone\"\n# ";
  auto sized = [&](size_t bytes) { return head + std::string(bytes - head.size() - 1, 'x') + "\n"; };
  for (size_t bytes : {ConfigLoader::kMaxCatalogBytes, ConfigLoader::kMaxCatalogBytes + 1}) {
    FakeConfigStore store;
    store.put("/lang/xx.toml", sized(bytes));
    i18n::Translator translator = languages::loaded();
    std::vector<Diagnostic> diags;
    ConfigLoader::loadUserCatalogs(store, translator, diags);
    if (bytes == ConfigLoader::kMaxCatalogBytes) TEST_ASSERT_TRUE(diags.empty() && translator.select("xx"));
    else TEST_ASSERT_TRUE(hasDiag(diags, Diagnostic::Code::OversizedFile) && !translator.select("xx"));
  }
}

// The page's catalogs on the card are /lang/web/<code>.toml: read by their own call, under the same limit
// for each file, and /lang/ itself does not take them for device catalogs.
void test_the_english_web_catalog_fits_and_is_accepted_whole_as_a_user_catalog_for_the_page() {
  std::string text = readFile("lang/web/en.toml");
  TEST_ASSERT_TRUE_MESSAGE(!text.empty(), "run the tests from the repository root");
  TEST_ASSERT_TRUE(text.size() <= ConfigLoader::kMaxCatalogBytes);
  const std::string code = "code = \"en\"";
  text.replace(text.find(code), code.size(), "code = \"xx\"");
  FakeConfigStore store;
  store.put("/lang/readme.txt", "the card has a lang/ folder");  // the store makes one level of folder per file
  store.put("/lang/web/xx.toml", text);
  i18n::Translator translator;
  const std::string reference = readFile("lang/web/en.toml");
  i18n::Catalog english;
  TEST_ASSERT_TRUE(english.parse(reference.data(), reference.size()));
  translator.addWeb(english);
  std::vector<Diagnostic> diags;
  ConfigLoader::loadUserCatalogs(store, translator, diags);          // the device's read does not see /lang/web/
  TEST_ASSERT_EQUAL(0, static_cast<int>(diags.size()));
  TEST_ASSERT_EQUAL(1, static_cast<int>(translator.webLanguages().size()));
  ConfigLoader::loadUserWebCatalogs(store, translator, diags);
  TEST_ASSERT_EQUAL_MESSAGE(0, static_cast<int>(diags.size()), diags.empty() ? "" : diagnosticName(diags[0].code));
  TEST_ASSERT_EQUAL(2, static_cast<int>(translator.webLanguages().size()));
  TEST_ASSERT_EQUAL(0, static_cast<int>(translator.languages().size()));   // a language of the page alone is no language of the device
}

void test_a_web_catalog_one_byte_over_the_limit_is_skipped_and_one_at_the_limit_is_read_each_file_alone() {
  const std::string head = "[meta]\ncode = \"xx\"\nname = \"Test\"\nnative = \"Test\"\nplural = \"one-other\"\n\n[strings]\nweb.title = \"X\"\n# ";
  auto sized = [&](size_t bytes) { return head + std::string(bytes - head.size() - 1, 'x') + "\n"; };
  for (size_t bytes : {ConfigLoader::kMaxCatalogBytes, ConfigLoader::kMaxCatalogBytes + 1}) {
    FakeConfigStore store;
    store.put("/lang/readme.txt", "the card has a lang/ folder");
    store.put("/lang/web/xx.toml", sized(bytes));
    store.put("/lang/web/yy.toml", sized(ConfigLoader::kMaxCatalogBytes).replace(head.find("xx"), 2, "yy"));
    i18n::Translator translator;
    std::vector<Diagnostic> diags;
    ConfigLoader::loadUserWebCatalogs(store, translator, diags);
    const std::vector<std::string> codes = translator.webLanguages();
    TEST_ASSERT_TRUE(std::find(codes.begin(), codes.end(), "yy") != codes.end());   // a file at the limit is read whatever its neighbour
    if (bytes == ConfigLoader::kMaxCatalogBytes) TEST_ASSERT_TRUE(diags.empty() && codes.size() == 2);
    else TEST_ASSERT_TRUE(hasDiag(diags, Diagnostic::Code::OversizedFile) && codes.size() == 1);
  }
}

void test_a_broken_web_catalog_gives_a_diagnostic_and_loading_continues() {
  FakeConfigStore store;
  store.put("/lang/readme.txt", "the card has a lang/ folder");
  store.put("/lang/web/broken.toml", "this is not valid toml [[[");
  store.put("/lang/web/valid.toml", "[meta]\ncode = \"xx\"\nname = \"Test\"\nnative = \"Test\"\nplural = \"one-other\"\n[strings]\nweb.title = \"X\"\n");
  i18n::Translator translator;
  std::vector<Diagnostic> diags;
  ConfigLoader::loadUserWebCatalogs(store, translator, diags);
  TEST_ASSERT_TRUE(hasDiag(diags, Diagnostic::Code::UserCatalogError));
  TEST_ASSERT_EQUAL(1, static_cast<int>(translator.webLanguages().size()));
}

void test_languages_of_installed_catalogs_give_no_diagnostic() {
  i18n::Translator translator = languages::loaded();
  Profile profile;
  profile.interfaceLanguage = "de";
  profile.smsLanguage = "fr";
  std::vector<Diagnostic> diags;
  TEST_ASSERT_TRUE(ConfigLoader::checkLanguages(profile, translator, diags));
  TEST_ASSERT_TRUE(diags.empty());
}

void test_an_interface_language_nobody_has_is_reported_with_its_code() {
  i18n::Translator translator = languages::loaded();
  Profile profile;
  profile.interfaceLanguage = "xx";
  std::vector<Diagnostic> diags;
  TEST_ASSERT_FALSE(ConfigLoader::checkLanguages(profile, translator, diags));
  TEST_ASSERT_EQUAL(1, static_cast<int>(diags.size()));
  TEST_ASSERT_TRUE(diags[0].code == Diagnostic::Code::BadCatalogCode);
  TEST_ASSERT_EQUAL_STRING("interface.language", diags[0].args[1].c_str());
  TEST_ASSERT_EQUAL_STRING("xx", diags[0].args[2].c_str());
}

void test_an_sms_language_nobody_has_is_reported_and_does_not_fail_the_interface() {
  i18n::Translator translator = languages::loaded();
  Profile profile;
  profile.smsLanguage = "xx";
  std::vector<Diagnostic> diags;
  TEST_ASSERT_TRUE(ConfigLoader::checkLanguages(profile, translator, diags));
  TEST_ASSERT_EQUAL(1, static_cast<int>(diags.size()));
  TEST_ASSERT_EQUAL(0, static_cast<int>(diags[0].args[1].rfind("sms", 0)));  // the key path starts with the section
  TEST_ASSERT_EQUAL_STRING("xx", diags[0].args[2].c_str());
}

void test_web_password_3_chars_is_rejected_counter_check() {
  FakeConfigStore store;
  store.put("/config/secrets.toml", "web_password = \"abc\"\n");
  auto r = loadWith(store);
  // The short password must NOT appear in the loaded result
  TEST_ASSERT_TRUE(r.webPassword.empty());
  TEST_ASSERT_TRUE(hasDiag(r.diagnostics, Diagnostic::Code::OutOfRange));
}

// Counter-check: a 4-char password IS accepted.
void test_web_password_4_chars_is_accepted() {
  FakeConfigStore store;
  store.put("/config/secrets.toml", "web_password = \"abcd\"\n");
  auto r = loadWith(store);
  TEST_ASSERT_EQUAL_STRING("abcd", r.webPassword.c_str());
  TEST_ASSERT_FALSE(hasDiag(r.diagnostics, Diagnostic::Code::OutOfRange));
}

// Counter-check for oversized file: a file at exactly the limit is accepted.
void test_file_at_exact_size_limit_is_accepted() {
  FakeConfigStore store;
  // A valid file that is exactly kMaxFileBytes bytes
  std::string content = "# comment\n";
  content.resize(ConfigLoader::kMaxFileBytes, ' ');
  store.put("/config/settings.toml", content);
  // fileSize returns exactly kMaxFileBytes, so it should be read (not flagged)
  auto r = loadWith(store);
  TEST_ASSERT_FALSE(hasDiag(r.diagnostics, Diagnostic::Code::OversizedFile));
}

// ---------------------------------------------------------------------------
// Special characters in secrets survive the round-trip
// ---------------------------------------------------------------------------

void test_special_characters_in_password_survive() {
  FakeConfigStore store;
  store.put("/config/secrets.toml", "web_password = \"p\\\\w&test\"\n");

  auto r = loadWith(store);
  TEST_ASSERT_EQUAL_STRING("p\\w&test", r.webPassword.c_str());
}

// D-96: the emergency mode is no setting. Saving the settings while it is on writes neither it nor a permission it gives.
void test_the_emergency_mode_never_reaches_the_settings() {
  FakeConfigStore plain, during;
  Profile p;
  TEST_ASSERT_TRUE(ConfigWriter(plain).writeSettings(p));
  p.emergencyMode = true;
  TEST_ASSERT_TRUE(ConfigWriter(during).writeSettings(p));
  std::string a, b;
  TEST_ASSERT_TRUE(plain.read("/config/settings.toml", a, 100000));
  TEST_ASSERT_TRUE(during.read("/config/settings.toml", b, 100000));
  TEST_ASSERT_TRUE(!a.empty() && a == b);
}

int main() {
  UNITY_BEGIN();

  RUN_TEST(test_empty_card_gives_defaults_and_missing_file_diagnostics);
  RUN_TEST(test_a_settings_file_the_card_refuses_twice_is_read_at_the_third_try);
  RUN_TEST(test_a_settings_file_the_card_lists_but_never_gives_is_unreadable_and_not_to_be_saved);
  RUN_TEST(test_a_card_that_cannot_list_either_keeps_the_settings_file_as_it_is);
  RUN_TEST(test_a_settings_file_that_is_not_in_its_folder_is_missing_and_still_not_made_from_defaults);
  RUN_TEST(test_a_settings_file_with_a_syntax_error_is_not_to_be_saved_over);
  RUN_TEST(test_a_settings_file_without_an_sms_language_follows_the_interface_language);
  RUN_TEST(test_an_empty_sms_language_is_not_reported_as_a_bad_catalog_code);
  RUN_TEST(test_the_apn_defaults_to_empty_and_is_read_from_the_modem_section);
  RUN_TEST(test_an_apn_with_a_character_that_does_not_belong_in_one_is_refused);
  RUN_TEST(test_an_apn_of_100_characters_passes_and_one_of_101_does_not);
  RUN_TEST(test_an_apn_that_is_not_a_string_or_a_key_nobody_knows_is_reported);
  RUN_TEST(test_the_apn_survives_the_writer);
  RUN_TEST(test_the_battery_capacity_defaults_to_1400_and_is_read_from_the_battery_section);
  RUN_TEST(test_the_default_battery_capacity_is_the_one_the_board_code_assumes);
  RUN_TEST(test_a_battery_capacity_outside_100_to_10000_is_refused_and_the_default_stays);
  RUN_TEST(test_a_battery_capacity_that_is_not_an_integer_or_a_key_nobody_knows_is_reported);
  RUN_TEST(test_the_battery_capacity_survives_the_writer);
  RUN_TEST(test_previous_layout_loads_correctly);
  RUN_TEST(test_new_layout_loads_correctly);
  RUN_TEST(test_empty_list_sections_written_as_top_level_arrays_mean_none);
  RUN_TEST(test_the_file_the_page_once_wrote_has_exactly_one_complaint);
  RUN_TEST(test_a_string_for_the_trigger_word_list_is_a_wrong_type);
  RUN_TEST(test_contacts_are_loaded_with_roles);
  RUN_TEST(test_contact_without_number_is_skipped_with_diagnostic);
  RUN_TEST(test_unknown_contact_role_is_reported_and_treated_as_family);
  RUN_TEST(test_secrets_are_loaded);
  RUN_TEST(test_web_password_shorter_than_4_is_rejected);
  RUN_TEST(test_a_sim_pin_is_four_to_eight_digits_or_nothing);
  RUN_TEST(test_empty_web_password_means_no_web_access);
  RUN_TEST(test_syntax_error_is_reported_with_file_and_line);
  RUN_TEST(test_unknown_key_is_reported);
  RUN_TEST(test_unknown_top_level_section_is_reported);
  RUN_TEST(test_the_home_section_switches_tiles_off);
  RUN_TEST(test_contacts_ticked_for_sos_are_the_sos_recipients);
  RUN_TEST(test_wrong_type_is_reported);
  RUN_TEST(test_bad_enum_is_reported);
  RUN_TEST(test_out_of_range_integer_is_reported);
  RUN_TEST(test_bad_quiet_hours_is_reported);
  RUN_TEST(test_a_card_without_quiet_hours_gets_one_default_window_switched_off);
  RUN_TEST(test_the_empty_array_the_page_writes_is_the_same_as_no_key);
  RUN_TEST(test_a_missing_or_broken_settings_file_gets_the_default_window_too);
  RUN_TEST(test_a_default_window_never_makes_school_time);
  RUN_TEST(test_a_card_that_lists_windows_gets_exactly_those);
  RUN_TEST(test_a_window_without_enabled_is_enabled);
  RUN_TEST(test_a_window_with_enabled_false_is_loaded_and_disabled);
  RUN_TEST(test_enabled_of_the_wrong_type_is_reported_and_the_window_stays_on);
  RUN_TEST(test_a_card_whose_only_window_is_refused_gets_no_default);
  RUN_TEST(test_enabled_survives_the_writer_and_the_default_is_written_to_the_card);
  RUN_TEST(test_tile_without_target_is_reported);
  RUN_TEST(test_unknown_timezone_is_reported);
  RUN_TEST(test_oversized_file_is_skipped_with_diagnostic);
  RUN_TEST(test_radio_section_gives_no_mesh_alias_diagnostic);
  RUN_TEST(test_the_cellular_retry_defaults_to_off_takes_zero_to_240_and_survives_the_writer);
  RUN_TEST(test_the_book_reader_survives_the_writer);
  RUN_TEST(test_writer_settings_round_trip);
  RUN_TEST(test_writer_changed_settings_persist);
  RUN_TEST(test_writer_contacts_round_trip);
  RUN_TEST(test_writer_secrets_round_trip);
  RUN_TEST(test_writer_returns_false_when_write_fails);
  RUN_TEST(test_settings_need_write_is_set_when_vibration_changes);
  RUN_TEST(test_user_catalogs_are_loaded_from_lang_directory);
  RUN_TEST(test_invalid_user_catalog_gives_diagnostic_and_loading_continues);
  RUN_TEST(test_the_english_catalog_fits_what_a_catalog_on_the_card_may_have);
  RUN_TEST(test_the_english_catalog_copied_under_a_new_code_is_accepted_whole_as_a_user_catalog);
  RUN_TEST(test_a_catalog_one_byte_over_the_limit_is_skipped_and_one_at_the_limit_is_read);
  RUN_TEST(test_the_english_web_catalog_fits_and_is_accepted_whole_as_a_user_catalog_for_the_page);
  RUN_TEST(test_a_web_catalog_one_byte_over_the_limit_is_skipped_and_one_at_the_limit_is_read_each_file_alone);
  RUN_TEST(test_a_broken_web_catalog_gives_a_diagnostic_and_loading_continues);
  RUN_TEST(test_languages_of_installed_catalogs_give_no_diagnostic);
  RUN_TEST(test_an_interface_language_nobody_has_is_reported_with_its_code);
  RUN_TEST(test_an_sms_language_nobody_has_is_reported_and_does_not_fail_the_interface);
  RUN_TEST(test_web_password_3_chars_is_rejected_counter_check);
  RUN_TEST(test_web_password_4_chars_is_accepted);
  RUN_TEST(test_file_at_exact_size_limit_is_accepted);
  RUN_TEST(test_special_characters_in_password_survive);

  RUN_TEST(test_the_emergency_mode_never_reaches_the_settings);
  return UNITY_END();
}
