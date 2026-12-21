#pragma once

// The radio's key pair on the card (D-63, item 6): hex in /radio-identity.txt in the root, plain text like
// everything on the card (D-55). The parents' page reaches it like any other file, behind the web password: its
// Files tab lists and shows it, the private key included, and can replace or delete it (docs/security.md). A file
// deleted there, or replaced by something that is no key pair (Damaged below), gives the node a new key pair at the
// next start of the radio. Without it the node is a stranger to every contact again after a restart, so a key pair
// that is on the card is never replaced by a new one.
//
// The card of the device refused a read now and then, and a write after a refused read once put defaults over the
// parents' settings (issue 113). So a read is tried kRadioIdentityReadTries times, and a file it still does not
// give counts as missing only when the root's listing does not show it either. A file that is there and was not
// read (Unreadable) is never written: the radio then runs with a new key pair until the next start, and the file
// keeps the old one. A file that was read and is not a key pair (Damaged) can be replaced, because nothing in it
// could be used.

#include <cstddef>
#include <cstdint>
#include <string>

#include "../hal/ConfigStore.h"

namespace board {

constexpr const char* kRadioIdentityPath = "/radio-identity.txt";
constexpr int kRadioIdentityReadTries = 3;
// The hex of a key pair, a line end and room for a hand-edited space; a larger file is not a key pair.
constexpr size_t kRadioIdentityMaxFileBytes = 512;

struct RadioIdentityFile {
  enum class State : uint8_t {
    Read,        // `bytes` is the stored key pair
    Missing,     // no such file on the card
    Unreadable,  // the card shows the file (or cannot list) but did not give it
    Damaged,     // read, but not hex of a key pair of the expected size
  };
  State state = State::Missing;
  std::string bytes;
};

// Reads the stored key pair; `keyBytes` is the size of one (the adapter's).
RadioIdentityFile readRadioIdentity(ConfigStore& store, size_t keyBytes);

// Stores a new key pair where the card has none (Missing) or one that is not a key pair (Damaged); never over a
// file that could not be read or one that was read. False when nothing was written, also when the write failed.
bool storeNewRadioIdentity(ConfigStore& store, RadioIdentityFile::State found, const std::string& bytes);

// Lower-case hex, two digits a byte.
std::string toHex(const std::string& bytes);
// Hex of either case; line ends and spaces are skipped. False, with `bytes` empty, for anything else or an odd
// count of digits.
bool fromHex(const std::string& text, std::string& bytes);

}  // namespace board
