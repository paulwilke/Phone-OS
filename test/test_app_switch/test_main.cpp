// The crash lock of an app (D-77): the one line `enabled` of its section goes to false, nothing else changes.

#include <unity.h>

#include <string>

#include <config/AppSwitch.h>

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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_app_is_switched_off_and_the_rest_of_the_file_stays);
  RUN_TEST(test_each_app_is_switched_off_alone);
  RUN_TEST(test_a_key_of_the_same_name_in_another_section_is_left_alone);
  RUN_TEST(test_an_app_already_off_or_not_in_the_file_changes_nothing);
  RUN_TEST(test_spaces_a_comment_and_a_last_line_without_a_newline_are_read);
  RUN_TEST(test_a_key_that_only_begins_with_enabled_is_not_it);
  return UNITY_END();
}
