// The languages the firmware carries (D-73, issue 99): by default every catalog of lang/, English first, each one
// the catalog of its own code and accepted by the parser. The device used to load a list written by hand that
// missed Czech and Slovak.

#include <unity.h>

#include <dirent.h>

#include <set>
#include <string>

#include "../../device/ShippedAssets.h"
#include <i18n/Catalog.h>

void setUp() {}
void tearDown() {}

namespace {

std::set<std::string> catalogsIn(const char* dir) {
  std::set<std::string> codes;
  if (DIR* d = opendir(dir)) {
    while (dirent* e = readdir(d)) {
      const std::string name = e->d_name;
      if (name.size() > 5 && name.compare(name.size() - 5, 5, ".toml") == 0) codes.insert(name.substr(0, name.size() - 5));
    }
    closedir(d);
  }
  return codes;
}

}  // namespace

void test_by_default_every_catalog_of_lang_is_carried_with_english_first() {
  std::set<std::string> carried;
  for (const shipped::Language& l : shipped::kLanguages) carried.insert(std::string(l.code));
  TEST_ASSERT_TRUE(catalogsIn("lang") == carried);
  TEST_ASSERT_TRUE(carried.count("cs") == 1 && carried.count("sk") == 1);
  TEST_ASSERT_EQUAL_STRING("en", std::string(shipped::kLanguages[0].code).c_str());
}

void test_each_language_carries_its_own_catalogs_and_they_parse() {
  for (const shipped::Language& l : shipped::kLanguages) {
    const std::string code(l.code);
    i18n::Catalog device;
    TEST_ASSERT_TRUE_MESSAGE(device.parse(l.device.data(), l.device.size()), code.c_str());
    TEST_ASSERT_EQUAL_STRING_MESSAGE(code.c_str(), device.code().c_str(), "device catalog");
    TEST_ASSERT_FALSE_MESSAGE(l.web.empty(), code.c_str());
    i18n::Catalog web;
    TEST_ASSERT_TRUE_MESSAGE(web.parse(l.web.data(), l.web.size()), code.c_str());
    TEST_ASSERT_EQUAL_STRING_MESSAGE(code.c_str(), web.code().c_str(), "web catalog");
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_by_default_every_catalog_of_lang_is_carried_with_english_first);
  RUN_TEST(test_each_language_carries_its_own_catalogs_and_they_parse);
  return UNITY_END();
}
