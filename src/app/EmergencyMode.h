#pragma once

// The emergency mode (D-94): for a disaster in which the mobile network may be gone for days. Anybody can switch it
// on at the device, by typing a word on its page; no switch of the parents' page is asked. It is separate from the
// SOS, which works in it as always.
//
// While it is on (one flag, `Profile::emergencyMode`, that the rules themselves ask):
//   * the radio may be used, whatever `features.radio` says (Profile::radioAvailable),
//   * any number may be called and anybody may call, a hidden number too (Profile::mayCall, mayBeCalledBy); who may
//     write an SMS does not change,
//   * there is no school time (Profile::schoolTime),
//   * the battery is spared: the modem is on only while it has a network or looks for one, and looks by itself
//     every half hour (Connectivity, the save mode it shares with the radio's emergency).
//
// **It stays on until somebody ends it**, over a restart and an empty battery: what is chosen is a line of words
// (`encode`), which the Runtime keeps on the card.
//
// **With the SOS.** There is one owner of the modem and the radio at any time. An SOS radio emergency (EmergencyRadio)
// that is running when the mode is switched on is taken over; while the mode is on none begins, because the mode has
// what it would bring. An SOS in the mode looks for the mobile network at once, switches the automatic search on
// again, so that its text leaves when there is a network, and the radio on when there is none at that moment.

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

  EmergencyMode(Profile& profile, Connectivity& connectivity, Positioning& positioning, EmergencyRadio& sosRadio, Logger& log)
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

  // An emergency or a pickup was started while the mode is on. `registered`: the device has a network now.
  void sosStarted(bool registered);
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

  Profile& profile_;
  Connectivity& connectivity_;
  Positioning& positioning_;
  EmergencyRadio& sosRadio_;
  Logger& log_;
  Choices choices_;
  bool radioFailed_ = false;
  bool unsaved_ = false;
};
