#pragma once

// The Wi-Fi chip of the ESP32 behind the WifiRadio seam. Nothing is written to the flash
// (`persistent(false)`): the credentials are on the card and nowhere else. The access point uses channel 6,
// is not hidden and takes at most two stations: whoever sets the device up is alone, and every further station
// costs current and gives an attacker more to try.
//
// Built, not measured: the first run on the device is on the owner's list (docs/hardware/bring-up.md).
//
// Power save is off (D-86). Arduino 2.0.17 starts the station in modem sleep (WIFI_PS_MIN_MODEM): the radio
// sleeps between the access point's beacons. On 2026-12-22 the parents' page stalled in the middle of answers
// and the router then had no ARP entry for the phone, while WiFi.status() still read "connected". Modem sleep
// is the cheapest of the suspects to rule out; Wi-Fi runs only on request and switches itself off after the
// idle time, and the processor is kept awake while it runs anyway (power rule 8).
//
// The stack's own reports (signed in, signed out with a reason, address gained or lost) arrive on the
// "arduino_events" task. They are written into a ring of fixed buffers under a spinlock and taken out by the
// loop (takeEvents), which writes them to the log: the log is the loop's and must not be called from that task.

#include <WiFi.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>

#include <cstdio>
#include <string>
#include <vector>

#include <board/EventRing.h>
#include <board/WifiRadio.h>

#include "Esp32Heap.h"

class Esp32WifiRadio : public board::WifiRadio {
public:
  void beginStation(const std::string& ssid, const std::string& password) override {
    listen();
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);  // trying again is the controller's business
    WiFi.mode(WIFI_STA);
    // After mode(): Arduino keeps the type and applies it at STA_START, and applies it at once when the station
    // runs already, so the order of that event and this call does not matter (WiFiGeneric.cpp, 2.0.17).
    WiFi.setSleep(WIFI_PS_NONE);
    WiFi.setHostname("phone-os");
    // Arduino's default is a fast scan, which joins the first access point with the name that it finds, from
    // channel 1 upwards, and never compares signals: with several access points of one name the phone joined one
    // behind two walls on channel 1 at -79 to -91 dBm while another stood in the same room (seen 2026-12-22,
    // D-87). The scan of all channels takes a second or two more and lets the sort pick the strongest. That is
    // chosen once, at sign-in: the ESP32 does not roam, it keeps that access point until the link is lost.
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    WiFi.begin(ssid.c_str(), password.empty() ? nullptr : password.c_str());
  }
  bool beginAccessPoint(const std::string& ssid, const std::string& password) override {
    listen();
    WiFi.persistent(false);
    WiFi.mode(WIFI_AP);
    // The access point itself never sleeps; the setting is kept so that a station started later in this run
    // starts without modem sleep as well.
    WiFi.setSleep(WIFI_PS_NONE);
    return WiFi.softAP(ssid.c_str(), password.c_str(), 6, 0, 2);
  }
  void shutdown() override {
    WiFi.softAPdisconnect(true);
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);  // the chip is without power afterwards
  }
  board::StationLink stationLink() override {
    const wl_status_t s = WiFi.status();
    if (s == WL_CONNECTED) return board::StationLink::Connected;
    if (s == WL_CONNECT_FAILED || s == WL_NO_SSID_AVAIL) return board::StationLink::Failed;
    return board::StationLink::Connecting;
  }
  // The raw wl_status_t (stationLink() folds all but three values into "connecting"), what the link is like
  // (signal, channel, which access point by the last three bytes of its BSSID, the power-save mode the chip
  // really has) and the memory: a link that reads "not connected", or an answer that stalls, has to be explained
  // afterwards from this line alone. Three bytes tell the access points of one network apart and are all that
  // is needed; the whole address would identify the owner's equipment for no gain.
  std::string linkDetail() override {
    // The power save belongs to the station: with the access point alone the chip still reports the SDK's
    // default (min), which setSleep never touched and which does not apply.
    const wifi_mode_t mode = WiFi.getMode();
    wifi_ps_type_t ps = WIFI_PS_NONE;
    const char* psName = !(mode & WIFI_MODE_STA)      ? ((mode & WIFI_MODE_AP) ? "n/a (AP)" : "n/a (off)")
                         : esp_wifi_get_ps(&ps) != ESP_OK ? "?"
                         : ps == WIFI_PS_NONE             ? "none"
                         : ps == WIFI_PS_MIN_MODEM        ? "min"
                                                          : "max";
    wifi_ap_record_t ap = {};
    const bool joined = (mode & WIFI_MODE_STA) && esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    char bssid[16] = "-";
    if (joined) std::snprintf(bssid, sizeof(bssid), "..:%02x:%02x:%02x", ap.bssid[3], ap.bssid[4], ap.bssid[5]);
    char text[128];
    std::snprintf(text, sizeof(text), "status %d, rssi %d dBm, channel %u, bssid %s, ps %s, ", (int)WiFi.status(),
                  joined ? (int)ap.rssi : 0, joined ? (unsigned)ap.primary : (unsigned)WiFi.channel(), bssid, psName);
    return text + heapSummary();
  }
  std::vector<std::string> takeEvents() override {
    std::vector<std::string> out;
    char line[kEventWidth];
    for (;;) {
      portENTER_CRITICAL(&lock_);
      const bool got = events_.pop(line);
      portEXIT_CRITICAL(&lock_);
      if (!got) break;
      out.emplace_back(line);
    }
    portENTER_CRITICAL(&lock_);
    const uint32_t dropped = events_.takeDropped();
    portEXIT_CRITICAL(&lock_);
    if (dropped > 0) out.push_back(std::to_string(dropped) + " more reports were not kept");
    return out;
  }
  std::string stationAddress() override { return format(WiFi.localIP()); }
  std::string accessPointAddress() override { return format(WiFi.softAPIP()); }

private:
  static constexpr size_t kEventLines = 8;
  static constexpr size_t kEventWidth = 80;

  // Registered once, at the first start and not in the constructor: the object is a global of main.cpp, and
  // Arduino's list of handlers is a static of another file that may not be constructed yet then.
  void listen() {
    if (listening_) return;
    listening_ = true;
    WiFi.onEvent(onEvent);
  }

  // Runs on the "arduino_events" task: formats on its own stack and holds the lock only for the copy.
  static void onEvent(arduino_event_t* event) {
    char line[kEventWidth];
    switch (event->event_id) {
      case ARDUINO_EVENT_WIFI_STA_CONNECTED:
        std::snprintf(line, sizeof(line), "STA_CONNECTED channel %u", (unsigned)event->event_info.wifi_sta_connected.channel);
        break;
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
        const wifi_event_sta_disconnected_t& d = event->event_info.wifi_sta_disconnected;
        std::snprintf(line, sizeof(line), "STA_DISCONNECTED reason %u (%s), rssi %d", (unsigned)d.reason,
                      WiFi.disconnectReasonName((wifi_err_reason_t)d.reason), (int)d.rssi);
        break;
      }
      case ARDUINO_EVENT_WIFI_STA_LOST_IP: std::snprintf(line, sizeof(line), "STA_LOST_IP"); break;
      case ARDUINO_EVENT_WIFI_STA_GOT_IP: std::snprintf(line, sizeof(line), "STA_GOT_IP"); break;
      default: return;
    }
    portENTER_CRITICAL(&lock_);
    events_.push(line);
    portEXIT_CRITICAL(&lock_);
  }

  static std::string format(const IPAddress& ip) {
    if (ip[0] == 0 && ip[1] == 0) return std::string();
    char text[16];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
    return text;
  }

  bool listening_ = false;
  static inline portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  static inline board::EventRing<kEventLines, kEventWidth> events_;
};
