// The crash lock of an app (D-77): the one line `enabled` of its section goes to false, nothing else changes.

#include <unity.h>

#include <string>

#include <config/AppSwitch.h>
#include <fakes/FakeConfigStore.h>

using config::switchOffApp;

void setUp() {}
void tearDown() {}

void test_the_app_is_switched_off_and_the_rest_of_the_file_stays() {
  std::string text = "# the parents' file\n[child]\nname = \"Alex\"\n\n[recorder]\nenabled = true\nlongest_minutes = 60\n\n[home]\nenabled = true\n";
  TEST_ASSERT_TRUE(switchOffApp(text, "recorder"));
  TEST_ASSERT_EQUAL_STRING(
      "# the parents' file\n[child]\nname = \"Alex\"\n\n[recorder]\nenabled = false\nlongest_minutes = 60\n\n[home]\nenabled = true\n",
      text.c_str());
}

void test_each_app_is_switched_off_alone() {
  // The book reader's crash lock (D-83) switches off the reader and leaves the recorder on, and the other way round.
  std::string text = "[recorder]\nenabled = true\n[reader]\nenabled = true\n";
  TEST_ASSERT_TRUE(switchOffApp(text, "reader"));
  TEST_ASSERT_EQUAL_STRING("[recorder]\nenabled = true\n[reader]\nenabled = false\n", text.c_str());
  TEST_ASSERT_TRUE(switchOffApp(text, "recorder"));
  TEST_ASSERT_EQUAL_STRING("[recorder]\nenabled = false\n[reader]\nenabled = false\n", text.c_str());
}

void test_a_key_of_the_same_name_in_another_section_is_left_alone() {
  std::string text = "[wifi]\nenabled = true\n[recorder]\nlongest_minutes = 60\n";
  TEST_ASSERT_FALSE(switchOffApp(text, "recorder"));
  TEST_ASSERT_EQUAL_STRING("[wifi]\nenabled = true\n[recorder]\nlongest_minutes = 60\n", text.c_str());
}

void test_an_app_already_off_or_not_in_the_file_changes_nothing() {
  std::string off = "[recorder]\nenabled = false # by the parents\n";
  TEST_ASSERT_FALSE(switchOffApp(off, "recorder"));
  std::string none = "[child]\nname = \"Alex\"\n";
  TEST_ASSERT_FALSE(switchOffApp(none, "recorder"));
}

void test_spaces_a_comment_and_a_last_line_without_a_newline_are_read() {
  std::string text = "  [recorder]  \r\n  enabled=true   # on since December";
  TEST_ASSERT_TRUE(switchOffApp(text, "recorder"));
  TEST_ASSERT_EQUAL_STRING("  [recorder]  \r\nenabled = false", text.c_str());
}

void test_a_key_that_only_begins_with_enabled_is_not_it() {
  std::string text = "[recorder]\nenabled_by = true\n";
  TEST_ASSERT_FALSE(switchOffApp(text, "recorder"));
}

// The lock at a start: written when the card answers; when it does not (after a crash the card may not answer at
// the first start), false, so that the host keeps the mark for the next start. An app already off needs nothing.
void test_the_lock_is_written_or_said_to_be_tried_again() {
  const std::string on = "[reader]\nenabled = true\n";
  FakeConfigStore store;
  store.put("/config/settings.toml", on);
  store.refuseReads("/config/settings.toml");
  TEST_ASSERT_FALSE(config::applyCrashLock(store, "reader"));
  store.refuseReads("");
  store.failAllWrites(true);
  TEST_ASSERT_FALSE(config::applyCrashLock(store, "reader"));
  std::string text;
  TEST_ASSERT_TRUE(store.read("/config/settings.toml", text, 1000));
  TEST_ASSERT_EQUAL_STRING(on.c_str(), text.c_str());
  store.failAllWrites(false);
  TEST_ASSERT_TRUE(config::applyCrashLock(store, "reader"));
  TEST_ASSERT_TRUE(store.read("/config/settings.toml", text, 1000));
  TEST_ASSERT_EQUAL_STRING("[reader]\nenabled = false\n", text.c_str());
  store.failAllWrites(true);
  TEST_ASSERT_TRUE(config::applyCrashLock(store, "reader"));     // off already: nothing to write
  TEST_ASSERT_TRUE(config::applyCrashLock(store, "recorder"));   // not in the file: off by default
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_app_is_switched_off_and_the_rest_of_the_file_stays);
  RUN_TEST(test_each_app_is_switched_off_alone);
  RUN_TEST(test_a_key_of_the_same_name_in_another_section_is_left_alone);
  RUN_TEST(test_an_app_already_off_or_not_in_the_file_changes_nothing);
  RUN_TEST(test_spaces_a_comment_and_a_last_line_without_a_newline_are_read);
  RUN_TEST(test_a_key_that_only_begins_with_enabled_is_not_it);
  RUN_TEST(test_the_lock_is_written_or_said_to_be_tried_again);
  return UNITY_END();
}
