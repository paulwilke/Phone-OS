#include "SafePath.h"

#include <cstring>

namespace safepath {
namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

bool sameIgnoringCase(const char* a, const char* b, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    if (lower(a[i]) != lower(b[i])) return false;
  }
  return true;
}

bool allowed(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
         c == '_' || c == '-';
}

// The length of the UTF-8 character that starts with `c`, 0 when it cannot start one.
size_t utf8Length(unsigned char c) {
  if (c < 0x80) return 1;
  if (c >= 0xC2 && c <= 0xDF) return 2;
  if ((c & 0xF0) == 0xE0) return 3;
  if (c >= 0xF0 && c <= 0xF4) return 4;
  return 0;
}

}  // namespace

bool validBookName(const char* name, size_t length) {
  if (!name || length == 0 || length > kMaxBookName || name[0] == '.') return false;
  for (size_t i = 0; i < length;) {
    const unsigned char c = (unsigned char)name[i];
    if (c < 0x20 || c == 0x7F || strchr("/\\:*?\"<>|", c)) return false;
    const size_t len = utf8Length(c);
    if (len == 0 || i + len > length) return false;
    for (size_t k = 1; k < len; ++k)
      if (((unsigned char)name[i + k] & 0xC0) != 0x80) return false;
    // No overlong forms and no surrogates: one spelling for each name.
    if (len == 3 && ((c == 0xE0 && (unsigned char)name[i + 1] < 0xA0) || (c == 0xED && (unsigned char)name[i + 1] >= 0xA0)))
      return false;
    if (len == 4 && ((c == 0xF0 && (unsigned char)name[i + 1] < 0x90) || (c == 0xF4 && (unsigned char)name[i + 1] >= 0x90)))
      return false;
    i += len;
  }
  return name[length - 1] != ' ' && name[length - 1] != '.';
}

Result check(const char* path) {
  if (!path || path[0] != '/') return Result::NotAbsolute;
  const size_t n = strlen(path);
  // A file directly in the books folder: the name rule of books.
  const size_t books = strlen(kBooksDir);
  if (n > books && sameIgnoringCase(path, kBooksDir, books) && !strchr(path + books, '/')) {
    const char* name = path + books;
    const size_t length = n - books;
    const size_t suffix = strlen(kTempSuffix);
    if (length >= suffix && sameIgnoringCase(name + length - suffix, kTempSuffix, suffix)) return Result::Reserved;
    // a Mac's leftover has its book's name after "._", so it may be two bytes longer
    const bool macLeftover = length > 2 && name[0] == '.' && name[1] == '_';
    if (length > kMaxBookName + (macLeftover ? 2 : 0)) return Result::SegmentTooLong;
    if (validBookName(name, length)) return Result::Ok;
    return macLeftover && validBookName(name + 2, length - 2) ? Result::Ok : Result::BadCharacter;
  }
  if (n > kMaxLength) return Result::TooLong;
  if (n == 1) return Result::Ok;  // the root

  // One name at a time. An empty name is only fine as the end ("/dir/"), and a name
  // of dots only is a parent or current directory in disguise.
  size_t i = 1;
  const char* lastName = nullptr;
  size_t lastLength = 0;
  while (i <= n) {
    size_t j = i;
    bool dotsOnly = true;
    while (j < n && path[j] != '/') {
      if (!allowed(path[j])) return Result::BadCharacter;
      if (path[j] != '.') dotsOnly = false;
      ++j;
    }
    const size_t length = j - i;
    if (length == 0) {
      if (i != n) return Result::EmptySegment;
      break;
    }
    if (dotsOnly) return Result::DotSegment;
    if (length > kMaxSegment) return Result::SegmentTooLong;
    lastName = path + i;
    lastLength = length;
    i = j + 1;
  }
  const size_t suffix = strlen(kTempSuffix);
  if (lastName && lastLength >= suffix && sameIgnoringCase(lastName + lastLength - suffix, kTempSuffix, suffix)) {
    return Result::Reserved;
  }
  return Result::Ok;
}

bool inConfigDir(const char* path) {
  return path && strlen(path) >= 8 && sameIgnoringCase(path, "/config/", 8);
}

bool endsWith(const char* s, const char* suffix) {
  if (!s || !suffix) return false;
  const size_t a = strlen(s), b = strlen(suffix);
  return a >= b && sameIgnoringCase(s + a - b, suffix, b);
}

bool sameFile(const char* a, const char* b) {
  if (!a || !b) return false;
  const size_t n = strlen(a);
  return n == strlen(b) && sameIgnoringCase(a, b, n);
}

}  // namespace safepath
