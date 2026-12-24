#pragma once

// The emergency mode (D-96): for a disaster in which the mobile network may be gone for days. Anybody can switch it
// on at the device, by typing a word on its page; no switch of the parents' page is asked. It is separate from the
// SOS, which works in it as always.
//
// While it is on (one flag, `Profile::emergencyMode`, that the rules themselves ask):
//   * the radio may be used, whatever `features.radio` says (Profile::radioAvailable),
//   * any number may be called and written an SMS, and anybody may call and write, a hidden number too
//     (Profile::mayCall, mayWriteTo, mayReach); what the child may write (free text or not) does not change,
//   * there is no school time (Profile::schoolTime),
//   * the battery is spared: the modem is on only while it has a network or looks for one, and looks by itself
//     every half hour (Connectivity, the save mode it shares with the radio's emergency).
//
// **It stays on until somebody ends it**, over a restart and an empty battery: what is chosen is a line of words
// (`encode`), which the Runtime keeps on the card.
//
// **The SOS is another thing and is not changed** (owner, 2026-12-24): it knows nothing of the mode, and its radio
// emergency (EmergencyRadio) begins and ends in the mode as it does without it. The mode only looks on: when an SOS
// begins it switches the modem and the automatic search on, should somebody have switched them off, so that the text
// can leave; and a radio switched on in the mode runs on when the SOS is ended.

#include <string>

#include "Connectivity.h"
#include "EmergencyRadio.h"
#include "Logger.h"
#include "Positioning.h"
#include "Profile.h"

class EmergencyMode {
public:
  // What the person has chosen on the page.
  struct Choices {
    bool on = false;
    bool radio = false;
    bool modemOff = false;  // switched off by hand: each search is a short visit to the network
    bool search = true;     // the automatic search
    bool gps = false;       // the receiver runs all the time; off, it still runs for an SOS or the position page
  };

  EmergencyMode(Profile& profile, Connectivity& connectivity, Positioning& positioning, const EmergencyRadio& sosRadio, Logger& log)
      : profile_(profile), connectivity_(connectivity), positioning_(positioning), sosRadio_(sosRadio), log_(log) {}

  bool active() const { return choices_.on; }
  const Choices& choices() const { return choices_; }

  // The word was typed. Nothing happens when it is on.
  void start();
  // It is taken out: the radio stops, the mobile network is on, the parents' rules hold again. False when it was off.
  bool end();
  // As the card had it, at a start of the device.
  void restore(const std::string& words);

  // The page's switches; false, and nothing changes, while the mode is off or when the switch was refused.
  bool setRadio(bool on);
  bool setModem(bool on);
  bool setSearch(bool on);
  bool setGps(bool on);

  // Told at every pass whether an emergency or a pickup runs, and whether the text of one has not left yet. The beginning
  // is that of the ping: a new SOS switches on what was switched off by hand while the text of an earlier one waits.
  void watchSos(bool running, bool textWaits);
  // The host could not start the radio.
  void radioStartFailed();
  bool radioFailed() const { return radioFailed_; }

  // The choices as words, for the card, and back; a word that is not known is ignored.
  static std::string encode(const Choices& choices);
  static Choices decode(const std::string& words);
  // True once after every change that is to be kept.
  bool takeUnsaved();
  void noteNotSaved() { unsaved_ = true; }

private:
  void hold(bool on);
  void wantRadio(bool on);

  Profile& profile_;
  Connectivity& connectivity_;
  Positioning& positioning_;
  const EmergencyRadio& sosRadio_;
  Logger& log_;
  Choices choices_;
  bool sosRunning_ = false;
  bool sosTextWaits_ = false;
  bool radioFailed_ = false;
  bool unsaved_ = false;
};
