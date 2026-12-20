#pragma once

// The codec's microphone and speaker on the ESP32-S3 (hal/Sound.h, D-77).
//
// I2S port 0 as master: MCLK GPIO38 (256 x 16 kHz), BCLK 39, LRCK 18, data to the codec 40, from the codec 17 (the
// schematic and the maker's example; the probe of 2026-12-17 heard a tone go out and come back). Both directions
// run at once, as in the probe that worked; the unused one carries silence. The codec puts its one microphone on
// both slots, so the left slot is taken.
//
// A task of its own on core 0 moves the samples between I2S and a ring buffer of 8 seconds in PSRAM, so that a
// frame of the display or a slow card write in the loop loses nothing. The task never touches I2C, the card, the
// log or the core: the codec is set up and put to sleep by the loop (start(), stop()), which owns the I2C bus.

#include <Arduino.h>
#include <driver/i2s.h>
#include <esp_heap_caps.h>

#include <atomic>

#include <board/Es8311.h>
#include <board/SpeakerRoute.h>
#include <board/SpscRing.h>
#include <hal/Sound.h>

class Esp32Sound : public Sound {
public:
  static constexpr size_t kRingSamples = 8 * 16000;  // 8 s, 256 KB
  static constexpr size_t kFrames = 256;              // per I2S transfer: 16 ms

  Esp32Sound(board::Es8311& codec, board::SpeakerRoute& speaker) : codec_(codec), speaker_(speaker) {}

  bool startRecording(uint32_t sampleRate) override { return start(sampleRate, true); }
  bool startPlayback(uint32_t sampleRate) override { return start(sampleRate, false); }

  void stop() override {
    if (!running_) return;
    running_ = false;
    for (int i = 0; i < 50 && !taskDone_; ++i) delay(5);   // the task ends within one transfer
    if (!recording_) speaker_.codec(false);   // a call that holds the speaker keeps it (SpeakerRoute)
    codec_.standby();
    i2s_driver_uninstall(I2S_NUM_0);
  }
  bool running() const override { return running_ && !failed_; }

  size_t read(int16_t* out, size_t max) override { return ring_ ? ring_->pop(out, max) : 0; }
  size_t write(const int16_t* samples, size_t count) override { return ring_ ? ring_->push(samples, count) : 0; }
  // The buffer is empty and the task has sent silence long enough to have flushed the DMA buffers.
  bool drained() const override { return !ring_ || (ring_->size() == 0 && silentTransfers_ >= 10); }
  uint32_t lost() const override { return lost_; }
  void setPlaybackGain(int decibels) override {
    gainDb_ = decibels;
    if (running_ && !recording_) codec_.setVolume(board::Es8311::volumeOf(decibels));
  }

private:
  bool start(uint32_t sampleRate, bool recording) {
    if (running_) stop();
    if (!storage_) storage_ = (int16_t*)heap_caps_malloc(kRingSamples * sizeof(int16_t), MALLOC_CAP_SPIRAM);
    if (!storage_) return false;
    if (!ring_) ring_ = new board::SpscRing<int16_t>(storage_, kRingSamples);
    ring_->clear();
    lost_ = 0;
    silentTransfers_ = 0;
    failed_ = false;
    settleFrames_ = sampleRate * 2 / 5;   // 400 ms, see run()

    i2s_config_t cfg = {};
    cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX);
    cfg.sample_rate = sampleRate;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.dma_buf_count = 8;
    cfg.dma_buf_len = kFrames;
    cfg.tx_desc_auto_clear = true;   // silence when nothing is written
    cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    if (i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr) != ESP_OK) return false;
    i2s_pin_config_t pins = {};
    pins.mck_io_num = 38;
    pins.bck_io_num = 39;
    pins.ws_io_num = 18;
    pins.data_out_num = 40;
    pins.data_in_num = 17;
    if (i2s_set_pin(I2S_NUM_0, &pins) != ESP_OK) {
      i2s_driver_uninstall(I2S_NUM_0);
      return false;
    }
    delay(20);   // the codec locks to the clocks before it is woken
    if (!codec_.start()) {
      i2s_driver_uninstall(I2S_NUM_0);
      return false;
    }
    recording_ = recording;
    if (!recording) {
      codec_.setVolume(board::Es8311::volumeOf(gainDb_));   // start() set 0 dB
      speaker_.codec(true);
    }
    running_ = true;
    taskDone_ = false;
    if (xTaskCreatePinnedToCore(&Esp32Sound::task, "sound", 4096, this, 5, nullptr, 0) != pdPASS) {
      running_ = false;
      if (!recording) speaker_.codec(false);
      codec_.standby();
      i2s_driver_uninstall(I2S_NUM_0);
      return false;
    }
    return true;
  }

  static void task(void* self) {
    static_cast<Esp32Sound*>(self)->run();
    vTaskDelete(nullptr);
  }

  void run() {
    int16_t stereo[2 * kFrames];
    int16_t mono[kFrames];
    // The codec's ADC clicks when it starts: measured on the device on 2026-12-18 in 25 ms windows, silence for
    // 25 ms, then full scale up to 100 ms, dying away until 325 ms, the room's level after. A recording that began
    // with that click would sound broken, so the first 400 ms are read and not passed on.
    uint32_t settle = settleFrames_;
    while (running_) {
      size_t bytes = 0;
      if (recording_) {
        if (i2s_read(I2S_NUM_0, stereo, sizeof stereo, &bytes, pdMS_TO_TICKS(100)) != ESP_OK) {
          failed_ = true;
          break;
        }
        const size_t frames = bytes / 4;
        if (settle > 0) {
          settle = frames >= settle ? 0 : settle - (uint32_t)frames;
          continue;
        }
        for (size_t i = 0; i < frames; ++i) mono[i] = stereo[2 * i];
        const size_t taken = ring_->push(mono, frames);
        if (taken < frames) lost_ += frames - taken;
      } else {
        const size_t n = ring_->pop(mono, kFrames);
        for (size_t i = 0; i < kFrames; ++i) stereo[2 * i] = stereo[2 * i + 1] = i < n ? mono[i] : 0;
        silentTransfers_ = n == 0 ? silentTransfers_ + 1 : 0;
        if (i2s_write(I2S_NUM_0, stereo, sizeof stereo, &bytes, pdMS_TO_TICKS(100)) != ESP_OK) {
          failed_ = true;
          break;
        }
      }
    }
    taskDone_ = true;
  }

  board::Es8311& codec_;
  board::SpeakerRoute& speaker_;
  int16_t* storage_ = nullptr;
  board::SpscRing<int16_t>* ring_ = nullptr;
  std::atomic<bool> running_{false};
  std::atomic<bool> taskDone_{true};
  std::atomic<bool> failed_{false};
  std::atomic<uint32_t> lost_{0};
  std::atomic<uint32_t> silentTransfers_{0};
  bool recording_ = false;
  uint32_t settleFrames_ = 0;
  int gainDb_ = 0;
};
