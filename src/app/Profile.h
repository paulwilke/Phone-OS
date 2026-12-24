#pragma once

// The settings the behaviour of the device depends on, as one plain struct: who is in the
// contact book, when school time is, which vibrations are on, what the child may do. The
// application core reads it and never parses anything: src/config/ConfigLoader reads the
// configuration files into this struct. Tests fill it through testing/ProfileBuilder.h.
//
// The defaults are the ones the device had before anybody wrote a settings file: the
// behaviour of a freshly flashed device must not depend on a file being there.

#include <cstdint>
#include <string>
#include <vector>

#include "ContactBook.h"
#include "LogLevel.h"
#include "MapLink.h"
#include "PhoneNumber.h"
#include "QuietHours.h"
#include "SmsCommand.h"
#include "TimeZone.h"
#include "WifiSettings.h"

// Which tiles of the home screen's second page the child sees ([home] in settings.toml). All are shown unless the
// parents switch one off; Wi-Fi and Status still need the parent tools, Motion a motion sensor.
struct HomeTiles {
  bool network = true;
  bool gps = true;
  bool clock = true;
  bool settings = true;
  bool wifi = true;
  bool motion = true;
  bool tests = true;
  bool status = true;
};

// The voice recorder ([recorder] in settings.toml, D-77): off unless the parents switch it on, and how long a
// recording until stopped may run (a recording forgotten overnight would empty the emergency phone).
struct RecorderSettings {
  bool enabled = false;
  int longestMinutes = 120;
};

// The book reader ([reader] in settings.toml, D-83): off unless the parents switch it on.
struct ReaderSettings {
  bool enabled = false;
};

struct Profile {
  // --- people and time ---
  phone::ContactBook contacts;
  QuietHours quietHours;
  // The numbers of the home-screen call actions, in the order the parents arranged them. They
  // may be called even when they are not in the contact book, and the first one is who the SOS
  // button reaches when it has no explicit target.
  std::vector<std::string> callTargets;
  // The contacts with `sos = true`, in the order of the file: the SOS goes to every one of them. Empty: the
  // SOS goes to the first call target, as in 4.0.
  std::vector<std::string> sosContacts;
  // The zone school time and the clock follow; nullptr = the clock keeps the offset it has.
  const tz::Zone* timeZone = nullptr;

  // --- what the child may do ---
  bool freeText = false;       // may write free text and choose any recipient
  bool radioAllowed = false;   // the long-range radio may be used (it still starts only on request)
  bool parentTools = false;    // settings and Wi-Fi are shown on the device
  // The emergency mode is on (D-96). **Not a setting**: EmergencyMode sets it while the device runs, no configuration
  // file has it and none is written with it. The rules below ask it.
  bool emergencyMode = false;
  HomeTiles home;
  RecorderSettings recorder;
  ReaderSettings reader;

  // --- vibration ---
  bool messageVibration = true;
  bool callVibration = true;
  bool quietCallVibration = false;  // a call in school time is rejected silently unless this is on

  // --- power and connectivity ---
  bool modemSleep = true;
  WifiSettings wifi;

  // --- what the device says ---
  std::string childName;                               // in the SOS texts; empty = anonymous texts
  std::string mapTemplate = maplink::defaultTemplate();
  // The access point name of the mobile data context the modem needs for the IMS (calls over LTE).
  // Empty: the modem's own contexts are left alone.
  std::string modemApn;
  // The size of the battery in mAh. The fuel gauge ships with a factory size that is not ours, and the device
  // writes this value into it at start when they differ (docs/hardware/hardware-lessons.md).
  int batteryCapacityMah = 1400;   // the T-Deck MAX cell (D-72, issue 96)
  std::string interfaceLanguage = "en";                // language code for the device UI; the child may change it in the options
  std::string smsLanguage;                             // the language of every SMS the device sends; empty = the interface language
  // Further words that trigger the remote query, besides the trigger word of every language of
  // the catalogs.
  std::vector<std::string> extraTriggers;
  bool remoteQueries = true;  // false: the device refuses every remote query (D-54)
  CommandNotice commandNotice = CommandNotice::History;  // how visible a remote query is on the device
  loglevel::Level logLevel = loglevel::Level::All;

  // --- radio ---
  std::string radioName = "phone-os";  // this device's name in the radio network
  std::string radioPeer;                // default peer to send radio messages to
  // During the radio's emergency the modem is off; every this many minutes it searches for a network (D-67).
  // 0 = never by itself (the radio page's control still works).
  uint32_t radioCellularRetryMinutes = 0;

  // The language the SMS go out in: the SMS language, or the interface language while that is not set.
  const std::string& smsLanguageInEffect() const { return smsLanguage.empty() ? interfaceLanguage : smsLanguage; }

  // May the long-range radio be used: the parents allow it, or the emergency mode is on.
  bool radioAvailable() const { return radioAllowed || emergencyMode; }

  // May the child call this number? It must be in the contact book (any spelling of the
  // number) or be the target of a call action. In the emergency mode every phone number may be called.
  bool mayCall(const std::string& number) const;
  // May the child write an SMS to this number? Anybody with free text; otherwise the same numbers as for a call, in the
  // emergency mode too. What the child may write (free text or the ready-made messages) stays `freeText`.
  // A name is nobody's number (an operator's or an alert's SMS comes from one) and cannot be written to.
  bool mayWriteTo(const std::string& number) const { return phone::isNumber(number, contacts.countryCode()) && (freeText || mayCall(number)); }
  // Is this a phone number that the emergency mode opens for calls and SMS?
  bool openedByEmergencyMode(const std::string& number) const;

  // May this sender reach the child? The household's central rule: only the contact book and the
  // targets of the call actions (the same number in any spelling; a name, a short code or nothing
  // at all is never allowed). There is no switch.
  bool mayReceiveFrom(const std::string& number) const;
  // The rule as it holds now, for a call and an SMS, with its one exception: in the emergency mode anybody may call and
  // write, also with a hidden number or a name.
  bool mayReach(const std::string& number) const { return emergencyMode || mayReceiveFrom(number); }

  // Whom the SOS button reaches: `target` if given, otherwise the first of sosRecipients(); empty when
  // there is nobody, in which case there is no SOS button.
  std::string sosRecipient(const std::string& target) const;
  // Everybody an SOS goes to: the ticked contacts, or else the first call target alone; empty when there
  // is nobody.
  std::vector<std::string> sosRecipients() const;

  // Is school time running? `epochUtc` 0 (time unknown) never locks, and the emergency mode has none. With `endMinute` the minute
  // of the day school time ends is returned.
  bool schoolTime(uint32_t epochUtc, int tzOffsetMinutes, int* endMinute = nullptr) const {
    return !emergencyMode && quietHours.active(epochUtc, tzOffsetMinutes, endMinute);
  }
};
