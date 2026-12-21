#pragma once

// Light sleep for the time the power logic allows. The processor wakes on the timer, on a key or touch
// (their interrupt lines change), and on the modem's ring line (an incoming call or text). **Nothing sleeps
// while a cable is attached**: the USB bridge of the ESP32-S3 is switched off in light sleep and the console
// disappears; that rule is the power policy's (docs/core/power-policy.md), this function only carries a decision out.
//
// A line wakes on a level, not an edge (that is what light sleep offers), and a line that already has the level
// ends the sleep at once: in the night of 2026-10-14 the keyboard's interrupt and the ring line read low before
// every one of 398,000 sleeps, and none lasted. So each line is armed with the level it does not have now: a
// line that idles high wakes on low, one that idles low wakes on high, whatever its polarity (decision D-34).
//
// While the radio runs, its DIO1 is a fourth wake line. MeshCore learns of a received (and a sent) packet only
// from the rising edge of DIO1, which an interrupt handler turns into a flag; a light sleep wakes on levels
// only, so an edge during it wakes nothing and is not reliably seen afterwards, and the line then stays high
// until the packet is read, which would never happen: the radio would be deaf for the rest of the emergency.
// So the line is armed on its high level, a sleep is not begun while it is high already, and its edge
// interrupt is put back with the interrupts of this core held, so that the level that ended the sleep runs the
// handler once when they are let go (held, a level interrupt would fire again and again before the edge is
// back). This is how MeshCore's own ESP32Board::sleep() does it on the same platform; not verified on this
// device (open point 9).
//
// DIO1 tells only of a packet on the air. A packet MeshCore holds in its queue for a later time raises nothing: the
// ACK of a received message goes 200 ms after it (TXT_ACK_DELAY), and the airtime budget or a busy channel can
// hold a packet back. A sleep would then end only at the timer, up to two seconds later, while the sender waits for
// the ACK about 2.7 s for one hop at this setting (500 + (6 x airtime + 250) ms by MeshCore's own formula, a short
// packet being about 320 ms on air): the ACK would come late and the message count as not confirmed. So the loop
// does not call this while MeshCore has a packet queued (MeshCoreRadio::hasWork()), the condition MeshCore's own
// firmware puts before its sleep (`hasPendingWork()` in its examples). The received message, whose ACK is queued
// with it, is then taken at the next pass, not after a sleep.

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <freertos/FreeRTOS.h>

#include <board/LoopStats.h>
#include <board/PinMap.h>

// What one sleep reports for the loop line (decision D-33): the wake lines that were low before it, which end a
// sleep at once, and what ended it.
struct SleepReport {
  uint8_t lowBefore = 0;   // board::LoopStats::lineBit(...) of every wake line that read low
  board::LoopStats::WakeCause cause = board::LoopStats::WakeCause::Other;
};

// A packet waiting in the radio: its DIO1 is high until the packet is read. The loop does not sleep then.
inline bool radioLineHigh() { return digitalRead(board::pin::kRadioDio1) == HIGH; }

inline SleepReport lightSleep(uint32_t milliseconds, bool radioRuns) {
  using board::LoopStats;
  static portMUX_TYPE radioLineMux = portMUX_INITIALIZER_UNLOCKED;
  SleepReport report;
  const struct { uint8_t pin; LoopStats::WakeLine line; } lines[] = {
      {board::pin::kKeyboardInterrupt, LoopStats::WakeLine::Keyboard},
      {board::pin::kTouchInterrupt, LoopStats::WakeLine::Touch},
      {board::pin::kModemRing, LoopStats::WakeLine::Ring},
  };
  for (const auto& l : lines) {
    const bool low = digitalRead(l.pin) == LOW;
    if (low) report.lowBefore |= LoopStats::lineBit(l.line);
    gpio_wakeup_enable((gpio_num_t)l.pin, low ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
  }
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup((uint64_t)milliseconds * 1000ULL);
  Serial.flush();
  const gpio_num_t radioLine = (gpio_num_t)board::pin::kRadioDio1;
  bool sleeps = true;
  if (radioRuns) {
    portENTER_CRITICAL(&radioLineMux);
    // A packet that came after the loop looked: no sleep, the next pass reads it.
    if (gpio_get_level(radioLine)) sleeps = false;
    else gpio_wakeup_enable(radioLine, GPIO_INTR_HIGH_LEVEL);
  }
  if (sleeps) esp_light_sleep_start();
  if (radioRuns) {
    if (sleeps) {
      gpio_wakeup_disable(radioLine);
      gpio_set_intr_type(radioLine, GPIO_INTR_POSEDGE);
    }
    portEXIT_CRITICAL(&radioLineMux);
  }
  if (!sleeps) return report;   // no sleep happened: "other", which the loop counts as no time asleep
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_TIMER: report.cause = LoopStats::WakeCause::Timer; break;
    case ESP_SLEEP_WAKEUP_GPIO: report.cause = LoopStats::WakeCause::Line; break;
    default: report.cause = LoopStats::WakeCause::Other; break;
  }
  return report;
}
