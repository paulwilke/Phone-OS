#include "EmergencyMode.h"

#include <sstream>

void EmergencyMode::hold(bool on) {
  choices_.on = on;
  profile_.emergencyMode = on;
  radioFailed_ = false;
}

void EmergencyMode::wantRadio(bool on) {
  choices_.radio = on;
  connectivity_.keepRadio(on);
}

void EmergencyMode::start() {
  if (choices_.on) return;
  choices_ = Choices();
  hold(true);
  unsaved_ = true;
  log_.log("Emergency mode on: calls are free, no school time, the radio may be used");
  // A radio switched on from its page goes on running; the one of an SOS is the SOS's.
  wantRadio(!sosRadio_.active() && (connectivity_.radioAttached() || connectivity_.radioStartPending()));
  connectivity_.enterEmergencyMode(choices_.search, false);
}

bool EmergencyMode::end() {
  if (!choices_.on) return false;
  positioning_.want(Positioning::Reason::EmergencyMode, false);
  connectivity_.keepRadio(false);
  if (!sosRadio_.active()) connectivity_.requestRadioStop();
  choices_ = Choices();
  hold(false);
  connectivity_.leaveEmergencyMode();
  unsaved_ = true;
  log_.log("Emergency mode off: ended on the device");
  return true;
}

void EmergencyMode::restore(const std::string& words) {
  const Choices stored = decode(words);
  if (!stored.on || choices_.on) return;
  choices_ = stored;
  if (sosRunning_ || sosTextWaits_) {   // the card gave the file late: what an SOS switches on when it begins is on
    unsaved_ = choices_.modemOff || !choices_.search;
    choices_.modemOff = false;
    choices_.search = true;
  }
  hold(true);
  log_.log("Emergency mode on: it was on before the start");
  connectivity_.enterEmergencyMode(choices_.search, choices_.modemOff);
  wantRadio(choices_.radio);
  if (choices_.radio) connectivity_.requestRadioStart();
  positioning_.want(Positioning::Reason::EmergencyMode, choices_.gps);
}

bool EmergencyMode::setRadio(bool on) {
  if (!choices_.on || (!on && sosRadio_.active())) return false;   // the radio of an SOS ends with it (D-62)
  radioFailed_ = false;
  wantRadio(on);
  if (on) connectivity_.requestRadioStart();
  else connectivity_.requestRadioStop();
  unsaved_ = true;
  log_.log(on ? "Emergency mode: radio switched on" : "Emergency mode: radio switched off");
  return true;
}

bool EmergencyMode::setModem(bool on) {
  if (!choices_.on || !connectivity_.setCellularEnabled(on)) return false;
  choices_.modemOff = !on;
  unsaved_ = true;
  return true;
}

bool EmergencyMode::setSearch(bool on) {
  if (!choices_.on) return false;
  choices_.search = on;
  connectivity_.setAutomaticSearch(on);
  unsaved_ = true;
  log_.log(on ? "Emergency mode: automatic network search on" : "Emergency mode: automatic network search off");
  return true;
}

bool EmergencyMode::setGps(bool on) {
  if (!choices_.on) return false;
  choices_.gps = on;
  positioning_.want(Positioning::Reason::EmergencyMode, on);
  unsaved_ = true;
  log_.log(on ? "Emergency mode: GPS switched on" : "Emergency mode: GPS switched off");
  return true;
}

void EmergencyMode::watchSos(bool running, bool textWaits) {
  const bool begins = running && !sosRunning_;
  sosRunning_ = running;
  sosTextWaits_ = textWaits;
  if (!choices_.on || !begins) return;
  setModem(true);
  if (!choices_.search) setSearch(true);
}

void EmergencyMode::radioStartFailed() {
  if (!choices_.on) return;
  wantRadio(false);
  radioFailed_ = true;
  unsaved_ = true;
  log_.log("Emergency mode: the radio did not start");
}

std::string EmergencyMode::encode(const Choices& choices) {
  if (!choices.on) return "off\n";
  std::string words = "on";
  if (choices.radio) words += " radio";
  if (choices.modemOff) words += " modem-off";
  if (!choices.search) words += " no-search";
  if (choices.gps) words += " gps";
  return words + "\n";
}

EmergencyMode::Choices EmergencyMode::decode(const std::string& words) {
  Choices choices;
  std::istringstream in(words);
  std::string word;
  while (in >> word) {
    if (word == "on") choices.on = true;
    else if (word == "radio") choices.radio = true;
    else if (word == "modem-off") choices.modemOff = true;
    else if (word == "no-search") choices.search = false;
    else if (word == "gps") choices.gps = true;
  }
  return choices;
}

bool EmergencyMode::takeUnsaved() {
  const bool was = unsaved_;
  unsaved_ = false;
  return was;
}
