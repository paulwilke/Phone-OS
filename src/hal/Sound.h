#pragma once

// Capability: the microphone and the speaker of the codec, for an app (the voice recorder, D-77).
//
// One direction at a time: recording or playing, never both. The samples are 16-bit mono at the rate asked for.
// Behind the interface a task of its own moves the samples between the codec and a buffer of several seconds,
// so that the loop, which a frame of the display or a card write may hold up for a second, never loses any:
// read() and write() only take from or give to that buffer, and never wait.
//
// Calls do not go through here: their sound runs in the modem. While a call has the speaker, playing is silent,
// and the app stops at the call anyway (apps::Conditions::callActive).

#include <cstddef>
#include <cstdint>

class Sound {
public:
  virtual ~Sound() = default;

  // Starts the microphone. False when the codec does not answer; nothing runs then.
  virtual bool startRecording(uint32_t sampleRate) = 0;
  // Starts the speaker. False when the codec does not answer.
  virtual bool startPlayback(uint32_t sampleRate) = 0;
  // Stops either, at once; what is still in the buffer of a playback is dropped, what was recorded stays to be read.
  virtual void stop() = 0;
  virtual bool running() const = 0;

  // Recording: takes up to `max` recorded samples out of the buffer; 0 when there are none yet.
  virtual size_t read(int16_t* out, size_t max) = 0;
  // Playback: gives up to `count` samples to the buffer; returns how many it took (fewer when it is full).
  virtual size_t write(const int16_t* samples, size_t count) = 0;
  // Playback: everything written has gone out of the speaker.
  virtual bool drained() const = 0;

  // Samples lost since the last start because the buffer was full (recording) or empty (playback): a loop that
  // was held up longer than the buffer lasts. Counted, never hidden.
  virtual uint32_t lost() const = 0;

  // The speaker's loudness in dB against the codec's 0 dB (-95 to +32); kept for every later playback and
  // applied at once to one that runs.
  virtual void setPlaybackGain(int decibels) = 0;
};
