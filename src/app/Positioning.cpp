#include "Positioning.h"

#include <cstdio>

void Positioning::want(Reason reason, bool on) {
  wanted_[static_cast<size_t>(reason)] = on;
  apply();
}

void Positioning::startStartupFix() {
  startupBegan_ = clock_.uptimeSeconds();
  log_.log("Positioning: start-up fix requested (time and first position)");
  want(Reason::StartupFix, true);
}

bool Positioning::active() { return power_.isEnabled(PowerDomain::Positioning); }

// The receiver follows the reasons. The switch is asked of the power capability every time it
// differs, so a switch that failed is tried again at the next poll instead of being forgotten.
// A switch that keeps failing is logged at its first failure and once more when it ends, with
// the number of tries: logged at every poll, it wrote about 50 lines a second while the expander
// was silent and rotated the history of the days before off the card (issue 103, D-74).
void Positioning::apply() {
  bool any = false;
  for (bool w : wanted_) any = any || w;
  if (any == power_.isEnabled(PowerDomain::Positioning)) {
    endFailures(false);
    return;
  }
  if (power_.setEnabled(PowerDomain::Positioning, any)) {
    endFailures(true);
    return;
  }
  if (failures_ > 0 && failingOn_ != any) endFailures(false);
  if (failures_ == 0) log_.log(any ? "Positioning cannot be switched on" : "Positioning cannot be switched off");
  failingOn_ = any;
  ++failures_;
}

void Positioning::endFailures(bool switched) {
  if (failures_ == 0) return;
  const char* end = switched ? (failingOn_ ? "Positioning switched on" : "Positioning switched off")
                             : (failingOn_ ? "Positioning not switched on and no longer wanted"
                                           : "Positioning not switched off and wanted again");
  char line[96];
  snprintf(line, sizeof line, "%s; failed tries: %lu", end, (unsigned long)failures_);
  log_.log(line);
  failures_ = 0;
}

// Fixes are read whether or not the receiver is on: when it is off the read says so, and when a
// failed switch left it off the start-up fix must still run out its time instead of waiting for
// a receiver that never starts.
void Positioning::poll() {
  apply();
  const uint32_t now = clock_.uptimeSeconds();
  GnssFix fix;
  if (receiver_.readFix(fix) && fix.valid) {
    last_ = fix;
    lastAt_ = now;
    haveFix_ = true;
    if (wants(Reason::StartupFix) && (fix.hdop <= kUsableHdop || now - startupBegan_ >= kAcceptAnySeconds)) {
      log_.log("Positioning: start-up fix received, receiver off");
      want(Reason::StartupFix, false);
      return;
    }
  }
  if (wants(Reason::StartupFix) && now - startupBegan_ >= kStartupFixSeconds) {
    log_.log("Positioning: start-up fix without result, receiver off");
    want(Reason::StartupFix, false);
  }
}

bool Positioning::lastKnownFix(GnssFix& out, uint32_t* ageSeconds) {
  if (!haveFix_) return false;
  out = last_;
  if (ageSeconds) *ageSeconds = clock_.uptimeSeconds() - lastAt_;
  return true;
}
