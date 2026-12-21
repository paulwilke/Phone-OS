#pragma once

// The one file format of the voice recorder (D-77): WAV, PCM, 16 bit, mono, 16 kHz, 1.9 MB a minute. Every player
// opens it, a computer included, and nothing needs to be decoded on the device. The two length fields are
// written when a recording ends; a recording cut short by a restart is put right at the next start from the
// file's size (Recorder::repair()).

#include <cstdint>
#include <string>

namespace apps {
namespace wav {

constexpr uint32_t kSampleRate = 16000;
constexpr uint32_t kHeaderBytes = 44;
constexpr uint32_t kBytesPerSecond = kSampleRate * 2;

inline void put32(std::string& s, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) s[at + i] = (char)((v >> (8 * i)) & 0xFF);
}
inline void put16(std::string& s, size_t at, uint16_t v) {
  s[at] = (char)(v & 0xFF);
  s[at + 1] = (char)(v >> 8);
}
inline uint32_t get32(const std::string& s, size_t at) {
  uint32_t v = 0;
  for (int i = 3; i >= 0; --i) v = (v << 8) | (uint8_t)s[at + i];
  return v;
}
inline uint16_t get16(const std::string& s, size_t at) { return (uint16_t)((uint8_t)s[at] | ((uint8_t)s[at + 1] << 8)); }

// The header for `dataBytes` of samples.
inline std::string header(uint32_t dataBytes) {
  std::string h(kHeaderBytes, '\0');
  h.replace(0, 4, "RIFF");
  put32(h, 4, 36 + dataBytes);
  h.replace(8, 8, "WAVEfmt ");
  put32(h, 16, 16);              // the size of the format block
  put16(h, 20, 1);               // PCM
  put16(h, 22, 1);               // mono
  put32(h, 24, kSampleRate);
  put32(h, 28, kBytesPerSecond);
  put16(h, 32, 2);               // bytes per frame
  put16(h, 34, 16);              // bits per sample
  h.replace(36, 4, "data");
  put32(h, 40, dataBytes);
  return h;
}

// The two length fields alone (offset 4 and 40), as written into an existing header.
inline std::string riffSize(uint32_t dataBytes) {
  std::string s(4, '\0');
  put32(s, 0, 36 + dataBytes);
  return s;
}
inline std::string dataSize(uint32_t dataBytes) {
  std::string s(4, '\0');
  put32(s, 0, dataBytes);
  return s;
}

// A header this recorder can play: its own format, nothing else. `dataBytes` is what the header says.
inline bool readable(const std::string& h, uint32_t& dataBytes) {
  if (h.size() < kHeaderBytes || h.compare(0, 4, "RIFF") != 0 || h.compare(8, 8, "WAVEfmt ") != 0 || h.compare(36, 4, "data") != 0)
    return false;
  if (get16(h, 20) != 1 || get16(h, 22) != 1 || get32(h, 24) != kSampleRate || get16(h, 34) != 16) return false;
  dataBytes = get32(h, 40);
  return true;
}

}  // namespace wav
}  // namespace apps
