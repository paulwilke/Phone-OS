#include "Connectivity.h"

#include "Cellular.h"
#include "OperatorLabel.h"

void Connectivity::poll() {
  if (wifi_) wifi_->poll(clock_.uptimeSeconds());
  noteModem();
  settleModem();
  if (saveMode_) pollSaveMode();
}

// The modem is off at last. Whoever wanted it back meanwhile gets it now, and a search counts from here.
void Connectivity::settleModem() {
  if (!goingDown_ || power_.isEnabled(PowerDomain::Cellular)) return;
  goingDown_ = false;
  if (!onAgain_) return;
  onAgain_ = false;
  switchModem(true);
  if (savePhase_ == SavePhase::Searching) savePhaseSince_ = clock_.uptimeSeconds();
}

bool Connectivity::switchModem(bool on) {
  const bool powered = power_.isEnabled(PowerDomain::Cellular);
  if (goingDown_ && powered) {   // it takes no new order before it is off: settleModem() carries this one out
    onAgain_ = on;
    return true;
  }
  goingDown_ = onAgain_ = false;
  if (powered == on) return true;
  if (!power_.setEnabled(PowerDomain::Cellular, on)) {
    log_.log(on ? "Cellular cannot be switched on" : "Cellular cannot be switched off");
    return false;
  }
  goingDown_ = !on && power_.isEnabled(PowerDomain::Cellular);
  powerCoordination_.noteModemAwake();   // off or just started: not asleep
  return true;
}

uint32_t Connectivity::searchMinutes() const {
  if (!emergencyMode_) return profile_.radioCellularRetryMinutes;
  return automaticSearch_ ? emergencySearchMinutes() : 0;
}

void Connectivity::startSearch(const char* why) {
  switchModem(true);
  savePhase_ = SavePhase::Searching;
  savePhaseSince_ = clock_.uptimeSeconds();
  log_.log(std::string("Save mode: the modem searches for a network (") + why + ")");
}

bool Connectivity::searchNow() {
  if (!saveMode_ || savePhase_ != SavePhase::Off) return false;
  startSearch("asked for");
  return true;
}

// The modem's searches in save mode (D-67).
void Connectivity::pollSaveMode() {
  const uint32_t now = clock_.uptimeSeconds();
  // In the emergency mode the modem stays on for an SOS until its text has left, as it does without the mode (D-96).
  // While the radio's emergency of the SOS holds save mode as well, the modem has its searches as without the mode.
  const bool hold = emergencyMode_ && sosNeedsModem_ && !sosSaveMode_;
  const bool begins = hold && !held_;
  if (held_ && !hold && savePhase_ == SavePhase::Searching) savePhaseSince_ = now;   // a whole window from here
  held_ = hold;
  if (begins && savePhase_ == SavePhase::Off) startSearch("an SOS");
  if (goingDown_) return;   // a search begins when the modem is on again (settleModem)
  // A text the modem has taken and not sent yet would be lost with it. With a network it leaves or fails soon; without
  // one (the modem restarted and kept it) it gets some time beyond the search and not the whole outage.
  const bool sending = emergencyMode_ && modem_.sending();
  const uint32_t since = now > savePhaseSince_ ? now - savePhaseSince_ : 0;
  const uint32_t window = kSaveSearchWindowSeconds + (sending ? kSendingSeconds : 0);
  switch (savePhase_) {
    case SavePhase::Off:
      if (searchMinutes() == 0 || since < searchMinutes() * 60u) return;
      startSearch("timer");
      return;
    case SavePhase::Searching:
      if (registered()) {
        savePhase_ = SavePhase::Online;
        savePhaseSince_ = now;
        log_.log("Save mode: network found, the modem stays on");
      } else if (since >= window && !hold) {
        switchModem(false);
        savePhase_ = SavePhase::Off;
        savePhaseSince_ = now;
        log_.log("Save mode: no network, the modem is off");
      }
      return;
    case SavePhase::Online:
      if (byHandOff_ && since >= kVisitSeconds && !modemNeeded_ && !hold && !sending) {
        switchModem(false);
        savePhase_ = SavePhase::Off;
        savePhaseSince_ = now;
        log_.log("Save mode: the visit to the network is over, the modem is off");
        return;
      }
      if (registered()) return;
      savePhase_ = SavePhase::Searching;   // a new window; the modem is on already
      savePhaseSince_ = now;
      log_.log("Save mode: network lost, the modem searches again");
      return;
  }
}

// Whether the modem has named a network since it was last switched on. Watched at every step, not only when
// the label is drawn, so that a restart of the modem between two pictures is not missed.
void Connectivity::noteModem() {
  const ModemState state = modem_.state();
  if (state == ModemState::Off || state == ModemState::PoweringOn || state == ModemState::Initializing) namedSinceOn_ = false;
  if (!modem_.operatorName().empty()) namedSinceOn_ = true;
}

bool Connectivity::setCellularEnabled(bool on) {
  if (emergencyMode_) {
    if (!on && !switchModem(false)) return false;
    byHandOff_ = !on;
    if (on && savePhase_ == SavePhase::Off) startSearch("by hand");
    if (!on) {
      savePhase_ = SavePhase::Off;
      savePhaseSince_ = clock_.uptimeSeconds();
      log_.log("Cellular switched off by hand");
    }
    return true;
  }
  if (saveMode_) {
    log_.log(on ? "Cellular on refused: the emergency radio decides when the modem searches"
                : "Cellular off refused: the emergency radio decides when the modem searches");
    return false;
  }
  if (cellularEnabled() == on) return true;
  if (!switchModem(on)) return false;
  log_.log(on ? "Cellular switched on" : "Cellular switched off");
  notices_.set(on ? NoticeKind::CellularSwitchedOn : NoticeKind::CellularSwitchedOff);
  return true;
}

bool Connectivity::registered() { return !goingDown_ && cellular::registered(power_, modem_); }

Connectivity::NetworkLabel Connectivity::networkLabel() {
  NetworkLabel label;
  const std::string op = modem_.operatorName();
  const ModemState state = modem_.state();
  noteModem();
  // Owner, 2026-10-08: after switching on, the status line said "Network" and "No calls yet" before the
  // operator's name. While the modem is on its way it says "Connecting".
  const bool modemOn = cellularEnabled() && state != ModemState::Off && state != ModemState::Error;
  if (op.empty() && modemOn && (!namedSinceOn_ || state != ModemState::Registering)) {
    label.kind = NetworkLabel::Kind::Connecting;
  } else if (!op.empty()) {
    char buffer[24];
    oplabel::shortName(op.c_str(), buffer, sizeof buffer);
    label.kind = NetworkLabel::Kind::Operator;
    label.name = buffer;
  } else if (radio_) {
    label.kind = NetworkLabel::Kind::Radio;
  }
  return label;
}

bool Connectivity::requestRadioStart() {
  if (!profile_.radioAvailable()) return false;
  if (radio_) {   // it runs, and a stop the host has not carried out yet is taken back
    const bool stopping = radioStopRequested_;
    radioStopRequested_ = false;
    return stopping;
  }
  radioStartRequested_ = true;
  return true;
}

bool Connectivity::takeRadioStartRequest() {
  const bool requested = radioStartRequested_;
  radioStartRequested_ = false;
  return requested;
}

bool Connectivity::requestRadioStop() {
  if (radioKept_) return false;
  if (!radio_) {
    radioStartRequested_ = false;
    return false;
  }
  radioStopRequested_ = true;
  return true;
}

bool Connectivity::takeRadioStopRequest() {
  const bool requested = radioStopRequested_;
  radioStopRequested_ = false;
  return requested;
}

void Connectivity::enterSaveMode() {
  if (sosSaveMode_) return;
  sosSaveMode_ = true;
  if (emergencyMode_) {   // it searches already; when it ends first, cellular is on, and so it is left to the SOS
    cellularWasOn_ = true;
    return;
  }
  cellularWasOn_ = cellularEnabled();
  // The modem is off between the searches (D-67); the timer starts now.
  switchModem(false);
  setWifiMode(WifiMode::Off);
  saveMode_ = true;
  savePhase_ = SavePhase::Off;
  savePhaseSince_ = clock_.uptimeSeconds();
  log_.log("Save mode on: the modem is off and searches on demand and by the timer, Wi-Fi off");
}

void Connectivity::leaveSaveMode() {
  if (!sosSaveMode_) return;
  sosSaveMode_ = false;
  if (emergencyMode_) return;   // its searches go on
  saveMode_ = false;
  savePhase_ = SavePhase::Off;
  savePhaseSince_ = 0;
  setCellularEnabled(cellularWasOn_);
  log_.log("Save mode off");
}

void Connectivity::enterEmergencyMode(bool automaticSearch, bool byHandOff) {
  if (emergencyMode_) return;
  setWifiMode(WifiMode::Off);
  emergencyMode_ = true;
  automaticSearch_ = automaticSearch;
  byHandOff_ = byHandOff;
  // The radio's emergency of an SOS may hold save mode already, with a search under way: that one goes on.
  const bool searching = saveMode_ && savePhase_ == SavePhase::Searching;
  saveMode_ = true;
  if (registered()) {
    savePhase_ = SavePhase::Online;
    savePhaseSince_ = clock_.uptimeSeconds();
  } else if (!searching) {
    startSearch("the emergency mode begins");
  }
}

void Connectivity::leaveEmergencyMode() {
  if (!emergencyMode_) return;
  emergencyMode_ = byHandOff_ = held_ = false;
  if (sosSaveMode_) {   // the radio's emergency of an SOS lasts longer: save mode is its own again
    cellularWasOn_ = true;
    setWifiMode(WifiMode::Off);
    return;
  }
  saveMode_ = false;
  savePhase_ = SavePhase::Off;
  savePhaseSince_ = 0;
  switchModem(true);
}

bool Connectivity::setWifiMode(WifiMode mode) {
  if (!wifi_) return false;
  if (mode != WifiMode::Off && saveMode_ && !emergencyMode_) {
    log_.log("Wi-Fi refused: the emergency radio keeps it off");
    return false;
  }
  const int battery = power_.batteryPercent();
  if (mode != WifiMode::Off && !power_.externalPower() && battery >= 0 && battery < kMinWifiBattery) {
    notices_.set(NoticeKind::WifiBatteryLow);
    log_.log("Wi-Fi refused: battery below 20 percent");
    return false;
  }
  const bool ok = wifi_->request(mode, clock_.uptimeSeconds());
  const char* name = mode == WifiMode::Station ? "home network" : mode == WifiMode::AccessPoint ? "access point" : "off";
  log_.log(std::string("Wi-Fi ") + name + (ok ? "" : " failed"));
  return ok;
}
