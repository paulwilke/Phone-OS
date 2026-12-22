#pragma once

// Paths that arrive from outside (the parents' web page, the USB console) must not
// leave the SD card and must not address anything odd. The check lives in one
// place and every storage implementation (device, simulator) uses it, instead of
// each one remembering "..", "//" and control characters for itself.
//
// A valid path is absolute and made of letters, digits and `. _ -` separated by
// single slashes. A blank is not allowed: no file on the card needs one and every
// special case is a trap.
//
// One folder is different: the books of the book reader (D-83) keep the names people gave them on a computer,
// "Grimms M\u00e4rchen.epub" with its blanks and letters of any language. A file directly in /books/ may have such
// a name (UTF-8, up to kMaxBookName bytes), still never a path: no slash or backslash, no name of dots, no
// control character, none of the characters FAT refuses, no blank or dot at its end (FAT would drop them). The
// files a Mac leaves next to each book it copies ("._" and the book's name) pass too, so that the parents' page
// lists them and can delete them; the reader does not take them for books (validBookName refuses them).
//
// The card is FAT, which does not tell upper from lower case, so everything that
// compares names (the scratch-file suffix, the configuration directory, file
// endings) ignores case too. Otherwise `/CONFIG/x` would be the configuration
// directory for the card and not for the check.

#include <cstddef>

namespace safepath {

// Longest path, and longest single name within it, in bytes.
constexpr size_t kMaxLength = 64;
constexpr size_t kMaxSegment = 40;

// The books folder and the longest name of a file in it, in bytes (D-83).
constexpr const char* kBooksDir = "/books/";
constexpr size_t kMaxBookName = 120;
// The longest path any rule allows, a Mac's leftover of a book ("._" and the book's name): what a buffer that
// holds a path must take.
constexpr size_t kMaxPath = sizeof("/books/._") - 1 + kMaxBookName;

// Suffix of the scratch file a safe write goes through. It belongs to the
// storage code, not to whoever sends a path, so a path ending in it is refused.
constexpr const char* kTempSuffix = ".tmp";

enum class Result {
  Ok,
  NotAbsolute,     // empty, null or not starting with "/"
  TooLong,         // more than kMaxLength bytes
  EmptySegment,    // "//" inside the path
  DotSegment,      // a name of dots only: ".", "..", "..."
  BadCharacter,    // anything outside letters, digits and . _ - (in the books folder: see above)
  SegmentTooLong,  // a name longer than kMaxSegment
  Reserved,        // a name ending in kTempSuffix
};

Result check(const char* path);
inline bool valid(const char* path) { return check(path) == Result::Ok; }

// True when `name` may be the name of a file in the books folder.
bool validBookName(const char* name, size_t length);

// True for paths below "/config/" (case-insensitive).
bool inConfigDir(const char* path);

// True when `s` ends with `suffix` (case-insensitive).
bool endsWith(const char* s, const char* suffix);

// True when `a` and `b` name the same file on the card (case-insensitive). A rule about one file
// ("secrets.toml cannot be deleted", "a configuration file is validated before it is written") must use
// this and never an exact comparison, or `/config/SECRETS.TOML` walks around it.
bool sameFile(const char* a, const char* b);

}  // namespace safepath
