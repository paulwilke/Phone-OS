// A build that leaves languages out (D-73): -D PHONE_OS_LANG_CS=0 -D PHONE_OS_LANG_SK=0, as a device that needs only
// English, German and French is built.

#include <unity.h>

#include <string>

#define PHONE_OS_LANG_CS 0
#define PHONE_OS_LANG_SK 0
#include "../../device/ShippedAssets.h"

void setUp() {}
void tearDown() {}

void test_a_language_switched_off_is_not_carried_and_the_others_are() {
  std::string codes;
  for (const shipped::Language& l : shipped::kLanguages) codes += std::string(l.code) + " ";
  TEST_ASSERT_EQUAL_STRING("en de fr ", codes.c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_language_switched_off_is_not_carried_and_the_others_are);
  return UNITY_END();
}
