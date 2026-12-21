// The radio's key pair on the card (D-63, item 6): read with retries, a new one stored only where the card has
// none or one that is not a key pair, never over a file the card did not give (the lesson of issue 113).

#include <unity.h>

#include <board/RadioIdentity.h>
#include <fakes/FakeConfigStore.h>

using namespace board;
using State = RadioIdentityFile::State;

void setUp() {}
void tearDown() {}

namespace {

constexpr size_t kKey = 96;  // MeshCore's private and public key, as the adapter keeps them

std::string keyPair(char first) {
  std::string bytes;
  for (size_t i = 0; i < kKey; ++i) bytes += static_cast<char>(first + i);
  return bytes;
}

}  // namespace

// ---- hex ---------------------------------------------------------------------------------------------------------

void test_hex_has_two_lower_case_digits_a_byte_and_reads_back() {
  const std::string bytes("\x00\x0f\xa5\xff", 4);
  TEST_ASSERT_EQUAL_STRING("000fa5ff", toHex(bytes).c_str());
  std::string back;
  TEST_ASSERT_TRUE(fromHex(toHex(bytes), back));
  TEST_ASSERT_TRUE(back == bytes);
}

void test_hex_skips_line_ends_and_spaces_and_takes_capitals() {
  std::string back;
  TEST_ASSERT_TRUE(fromHex("0F A5\r\nff\n", back));
  TEST_ASSERT_TRUE(back == std::string("\x0f\xa5\xff", 3));
}

void test_hex_with_an_odd_count_or_another_letter_is_refused_and_leaves_nothing() {
  std::string back = "old";
  TEST_ASSERT_FALSE(fromHex("abc", back));
  TEST_ASSERT_TRUE(back.empty());
  back = "old";
  TEST_ASSERT_FALSE(fromHex("0g", back));
  TEST_ASSERT_TRUE(back.empty());
}

// ---- reading -------------------------------------------------------------------------------------------------------

void test_a_stored_key_pair_is_read() {
  FakeConfigStore store;
  store.put(kRadioIdentityPath, toHex(keyPair('a')) + "\n");
  const RadioIdentityFile f = readRadioIdentity(store, kKey);
  TEST_ASSERT_TRUE(f.state == State::Read);
  TEST_ASSERT_TRUE(f.bytes == keyPair('a'));
}

void test_a_refused_open_is_tried_again() {
  FakeConfigStore store;
  store.put(kRadioIdentityPath, toHex(keyPair('a')));
  store.refuseNextSizes(kRadioIdentityReadTries - 1);
  const RadioIdentityFile f = readRadioIdentity(store, kKey);
  TEST_ASSERT_TRUE(f.state == State::Read);
  TEST_ASSERT_TRUE(f.bytes == keyPair('a'));
}

void test_a_file_the_card_shows_but_never_gives_is_unreadable_and_is_not_replaced() {
  FakeConfigStore store;
  const std::string stored = toHex(keyPair('a')) + "\n";
  store.put(kRadioIdentityPath, stored);
  store.refuseNextSizes(kRadioIdentityReadTries);
  const RadioIdentityFile f = readRadioIdentity(store, kKey);
  TEST_ASSERT_TRUE(f.state == State::Unreadable);
  TEST_ASSERT_TRUE(f.bytes.empty());
  TEST_ASSERT_FALSE(storeNewRadioIdentity(store, f.state, keyPair('z')));
  std::string now;
  TEST_ASSERT_TRUE(store.read(kRadioIdentityPath, now, kRadioIdentityMaxFileBytes));
  TEST_ASSERT_EQUAL_STRING(stored.c_str(), now.c_str());   // the old key pair is still there for the next start
}

void test_a_card_that_neither_gives_the_file_nor_lists_counts_as_unreadable() {
  FakeConfigStore store;
  store.failLists(true);
  const RadioIdentityFile f = readRadioIdentity(store, kKey);
  TEST_ASSERT_TRUE(f.state == State::Unreadable);
  TEST_ASSERT_FALSE(storeNewRadioIdentity(store, f.state, keyPair('z')));
}

void test_a_file_that_is_not_there_is_missing_and_a_new_key_pair_is_stored() {
  FakeConfigStore store;
  store.put("/config/settings.toml", "");
  const RadioIdentityFile f = readRadioIdentity(store, kKey);
  TEST_ASSERT_TRUE(f.state == State::Missing);
  TEST_ASSERT_TRUE(storeNewRadioIdentity(store, f.state, keyPair('z')));
  const RadioIdentityFile again = readRadioIdentity(store, kKey);
  TEST_ASSERT_TRUE(again.state == State::Read);
  TEST_ASSERT_TRUE(again.bytes == keyPair('z'));
}

void test_a_file_that_is_not_a_key_pair_is_damaged_and_may_be_replaced() {
  for (const std::string& content : {std::string("not hex"), toHex(keyPair('a')).substr(2), std::string(),
                                     std::string(kRadioIdentityMaxFileBytes + 1, 'a')}) {
    FakeConfigStore store;
    store.put(kRadioIdentityPath, content);
    const RadioIdentityFile f = readRadioIdentity(store, kKey);
    TEST_ASSERT_TRUE_MESSAGE(f.state == State::Damaged, content.c_str());
    TEST_ASSERT_TRUE(f.bytes.empty());
    TEST_ASSERT_TRUE(storeNewRadioIdentity(store, f.state, keyPair('z')));
    TEST_ASSERT_TRUE(readRadioIdentity(store, kKey).bytes == keyPair('z'));
  }
}

// ---- storing -----------------------------------------------------------------------------------------------------

void test_a_key_pair_that_was_read_is_never_written_again() {
  FakeConfigStore store;
  store.put(kRadioIdentityPath, toHex(keyPair('a')));
  const RadioIdentityFile f = readRadioIdentity(store, kKey);
  TEST_ASSERT_FALSE(storeNewRadioIdentity(store, f.state, keyPair('z')));
  TEST_ASSERT_TRUE(readRadioIdentity(store, kKey).bytes == keyPair('a'));
}

void test_a_failed_write_or_an_empty_key_pair_stores_nothing() {
  FakeConfigStore store;
  TEST_ASSERT_FALSE(storeNewRadioIdentity(store, State::Missing, std::string()));
  store.failAllWrites(true);
  TEST_ASSERT_FALSE(storeNewRadioIdentity(store, State::Missing, keyPair('z')));
  store.failAllWrites(false);
  TEST_ASSERT_TRUE(readRadioIdentity(store, kKey).state == State::Missing);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_hex_has_two_lower_case_digits_a_byte_and_reads_back);
  RUN_TEST(test_hex_skips_line_ends_and_spaces_and_takes_capitals);
  RUN_TEST(test_hex_with_an_odd_count_or_another_letter_is_refused_and_leaves_nothing);
  RUN_TEST(test_a_stored_key_pair_is_read);
  RUN_TEST(test_a_refused_open_is_tried_again);
  RUN_TEST(test_a_file_the_card_shows_but_never_gives_is_unreadable_and_is_not_replaced);
  RUN_TEST(test_a_card_that_neither_gives_the_file_nor_lists_counts_as_unreadable);
  RUN_TEST(test_a_file_that_is_not_there_is_missing_and_a_new_key_pair_is_stored);
  RUN_TEST(test_a_file_that_is_not_a_key_pair_is_damaged_and_may_be_replaced);
  RUN_TEST(test_a_key_pair_that_was_read_is_never_written_again);
  RUN_TEST(test_a_failed_write_or_an_empty_key_pair_stores_nothing);
  return UNITY_END();
}
