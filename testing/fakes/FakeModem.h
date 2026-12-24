#pragma once

// A modem that behaves like the contract says and is driven by the test.
//
// It settles at once: begin() leaves it Ready when a network and a usable SIM are
// there, Registering without a network, Error with a locked or missing SIM.
//
// Scripting the network and the SIM:
//   setNetwork(operatorName, bars, voice = VoiceStatus::Ready)   empty name = no network
//   setSimStatus(status)
// Scripting what arrives:
//   injectSms(phone, body, timestamp)
//   injectIncomingCall(phone)              false when it cannot ring (not Ready, no voice)
//   (calls need voice Ready: with SmsOnly or ImsMissing dial() refuses and sends nothing)
// Scripting the other side of a call (events come in the order a real modem delivers them):
//   remoteAnswer()    a dialled call connects          -> Connected
//   remoteBusy()      the number is busy               -> Busy
//   remoteNoAnswer()  nobody answers                   -> NoAnswer
//   failDial(reason, why = Unknown)  the call fails    -> DialFailed with the modem's line and a code
//   restartDuringCall()  the modem restarts            -> DialFailed(ModemRestarted) while dialling,
//                                                         Ended for a connected call
//   remoteHangup()    the other side ends: connected -> Ended, ringing -> Missed,
//                     dialling -> NoAnswer
// Scripting failures:
//   failNextSms(reason, count = 1)   the next messages are accepted and then reported
//                                    as failed, once each, with the modem's reason
//   takeTimeToShutDown(seconds)      as the real one, which finishes its running command first: state() stays what it
//                                    was, begin() does nothing and no text is taken until it is off
//   takeTimeToSend(seconds)          an accepted text leaves after that, and only with a network; until then
//                                    sending() is true and shutdown() fails it ("modem switched off")
//                                    Both count while the software polls the modem (pollSms).
//   setQueryAnswer(command, answer)  what query() will return; unknown commands give "OK"
//   setVolumeSupported(bool)
// Reading back: sent() (accepted messages; with takeTimeToSend those that have left), asleep(), callPhone().
// Powering down ends a call: connected -> Ended, ringing -> Missed, dialling -> Ended.

#include <deque>
#include <map>
#include <string>
#include <vector>

#include <drivers/AtParser.h>
#include <drivers/SmsPdu.h>
#include <hal/Clock.h>
#include <hal/Modem.h>

class FakeModem : public Modem {
public:
  struct SentSms {
    std::string phone;
    std::string body;
  };

  explicit FakeModem(Clock& clock) : clock_(clock) {}

  void begin() override {
    if (on_ || goingDown_) return;
    on_ = true;
    settle();
  }
  void shutdown() override {
    if (state_ == ModemState::InCall) finish(CallEventType::Ended, true);
    else if (state_ == ModemState::RingingIn) finish(CallEventType::Missed, false);
    else if (state_ == ModemState::Dialing) finish(CallEventType::Ended, false);
    for (const Outgoing& o : outbox_) failures_.push_back({o.sms.phone, "modem switched off"});
    outbox_.clear();
    if (on_ && shutdownSeconds_ > 0) {
      if (!goingDown_) offAtMs_ = clock_.uptimeMillis() + shutdownSeconds_ * 1000ull;
      goingDown_ = true;
      return;
    }
    off();
  }
  bool sending() const override { return !outbox_.empty(); }
  void sleep() override { asleep_ = true; }
  void wake() override { asleep_ = false; }

  bool sendSms(const std::string& phone, const std::string& body) override {
    if (!canSend() || !at::isValidDialString(phone.c_str()) || body.empty() || body.size() > kMaxSmsBytes) return false;
    sms::Coding coding;
    std::vector<sms::Part> parts;
    if (!sms::encode(phone, body, 1, coding, parts)) return false;   // more than 20 digits, bad UTF-8
    if (sendSeconds_ > 0) outbox_.push_back({{phone, body}, clock_.uptimeMillis() + sendSeconds_ * 1000ull});
    else sent_.push_back({phone, body});
    if (failingSms_ > 0) {
      --failingSms_;
      failures_.push_back({phone, failReason_});
    }
    return true;
  }
  bool pollSms(SmsMessage& out) override {
    work();
    if (!on_ || goingDown_ || inbox_.empty()) return false;
    out = inbox_.front();
    inbox_.pop_front();
    return true;
  }
  bool pollSendFailure(SmsFailure& out) override {
    if (failures_.empty()) return false;
    out = failures_.front();
    failures_.pop_front();
    return true;
  }

  bool dial(const std::string& phone) override {
    if (state_ != ModemState::Ready || voice_ != VoiceStatus::Ready || !at::isValidDialString(phone.c_str())) return false;
    callPhone_ = phone;
    state_ = ModemState::Dialing;
    return true;
  }
  bool answer() override {
    if (state_ != ModemState::RingingIn) return false;
    connect();
    return true;
  }
  bool hangup() override {
    if (state_ == ModemState::InCall) finish(CallEventType::Ended, true);
    else if (state_ == ModemState::RingingIn) finish(CallEventType::Missed, false);
    else if (state_ == ModemState::Dialing) finish(CallEventType::Ended, false);
    else return false;
    return true;
  }
  bool pollCallEvent(CallEvent& out) override {
    if (events_.empty()) return false;
    out = events_.front();
    events_.pop_front();
    return true;
  }

  // Levels outside 0 … 7 are clamped, as the real modem's own range is.
  bool setCallVolume(int level) override {
    if (!volumeSupported_) return false;
    volume_ = level < 0 ? 0 : (level > 7 ? 7 : level);
    return true;
  }
  int callVolume() const override { return volumeSupported_ ? volume_ : -1; }

  bool query(const std::string& command) override {
    // Only read forms: "AT+" something and a question mark at the end, no assignment.
    if (command.size() < 5 || command.compare(0, 3, "AT+") != 0 || command.back() != '?') return false;
    if (command.find('=') != std::string::npos || command.find(';') != std::string::npos) return false;
    const auto it = answers_.find(command);
    pendingAnswer_ = it == answers_.end() ? "OK" : it->second;
    hasAnswer_ = true;
    return true;
  }
  bool pollQueryResult(std::string& out) override {
    if (!hasAnswer_) return false;
    out = pendingAnswer_;
    hasAnswer_ = false;
    return true;
  }

  ModemState state() const override { return state_; }
  int signalBars() const override { return registered() ? bars_ : 0; }
  VoiceStatus voiceStatus() const override { return registered() ? voice_ : VoiceStatus::Unknown; }
  std::string operatorName() const override { return registered() ? operator_ : ""; }
  SimStatus simStatus() const override { return sim_; }

  // Scripting.
  void setNetwork(const std::string& operatorName, int bars, VoiceStatus voice = VoiceStatus::Ready) {
    operator_ = operatorName;
    bars_ = bars;
    voice_ = voice;
    settle();
  }
  void setSimStatus(SimStatus status) {
    sim_ = status;
    settle();
  }
  void injectSms(const std::string& phone, const std::string& body, uint32_t timestamp) {
    inbox_.push_back({phone, body, timestamp});
  }
  bool injectIncomingCall(const std::string& phone) {
    if (state_ != ModemState::Ready || voice_ != VoiceStatus::Ready) return false;
    callPhone_ = phone;
    state_ = ModemState::RingingIn;
    push(CallEventType::Incoming, 0, "");
    return true;
  }
  // The caller's number becomes known after the ring has begun (caller identification arrives
  // late, as on the real modem): the call is reported again with the number. Only while a call
  // rings.
  bool announceCaller(const std::string& phone) {
    if (state_ != ModemState::RingingIn) return false;
    callPhone_ = phone;
    push(CallEventType::Incoming, 0, "");
    return true;
  }
  void remoteAnswer() {
    if (state_ == ModemState::Dialing) connect();
  }
  void remoteBusy() { endDialled(CallEventType::Busy, ""); }
  void remoteNoAnswer() { endDialled(CallEventType::NoAnswer, ""); }
  void failDial(const std::string& reason, DialFailReason why = DialFailReason::Unknown) {
    endDialled(CallEventType::DialFailed, reason, why);
  }
  // A restart takes the call with it: one that was being set up failed, one that was
  // connected ended; a ringing one was never ours to answer.
  void restartDuringCall() {
    if (state_ == ModemState::Dialing) endDialled(CallEventType::DialFailed, "*ATREADY", DialFailReason::ModemRestarted);
    else if (state_ == ModemState::InCall) finish(CallEventType::Ended, true);
    else if (state_ == ModemState::RingingIn) finish(CallEventType::Missed, false);
  }
  void remoteHangup() {
    if (state_ == ModemState::InCall) finish(CallEventType::Ended, true);
    else if (state_ == ModemState::RingingIn) finish(CallEventType::Missed, false);
    else if (state_ == ModemState::Dialing) finish(CallEventType::NoAnswer, false);
  }
  void failNextSms(const std::string& reason, int count = 1) {
    failReason_ = reason;
    failingSms_ = count;
  }
  void setQueryAnswer(const std::string& command, const std::string& answer) { answers_[command] = answer; }
  void setVolumeSupported(bool supported) { volumeSupported_ = supported; }

  void takeTimeToShutDown(uint32_t seconds) { shutdownSeconds_ = seconds; }
  void takeTimeToSend(uint32_t seconds) { sendSeconds_ = seconds; }

  const std::vector<SentSms>& sent() const { return sent_; }
  bool asleep() const { return asleep_; }
  const std::string& callPhone() const { return callPhone_; }

private:
  bool simUsable() const { return sim_ == SimStatus::Ready || sim_ == SimStatus::Unknown; }
  bool inCallState() const {
    return state_ == ModemState::Dialing || state_ == ModemState::RingingIn || state_ == ModemState::InCall;
  }
  bool registered() const { return on_ && simUsable() && !operator_.empty() && (state_ == ModemState::Ready || inCallState()); }
  bool canSend() const { return registered() && !goingDown_; }

  struct Outgoing {
    SentSms sms;
    uint64_t atMs;
  };
  void off() {
    on_ = goingDown_ = false;
    state_ = ModemState::Off;
  }
  void work() {
    if (goingDown_ && clock_.uptimeMillis() >= offAtMs_) off();
    while (!outbox_.empty() && registered() && clock_.uptimeMillis() >= outbox_.front().atMs) {
      sent_.push_back(outbox_.front().sms);
      outbox_.pop_front();
    }
  }

  // The state of an idle modem follows the SIM and the network.
  void settle() {
    if (!on_ || inCallState()) return;
    if (!simUsable()) state_ = ModemState::Error;
    else if (operator_.empty()) state_ = ModemState::Registering;
    else state_ = ModemState::Ready;
  }
  void push(CallEventType type, uint32_t duration, const std::string& reason,
            DialFailReason why = DialFailReason::Unknown) {
    events_.push_back({type, callPhone_, duration, reason, why});
  }
  void connect() {
    state_ = ModemState::InCall;
    connectedAtMs_ = clock_.uptimeMillis();
    push(CallEventType::Connected, 0, "");
  }
  // Ends the current call with `type`; `connected` says whether to report its length.
  void finish(CallEventType type, bool connected) {
    const uint32_t duration = connected ? (uint32_t)((clock_.uptimeMillis() - connectedAtMs_) / 1000) : 0;
    push(type, duration, "");
    callPhone_.clear();
    state_ = ModemState::Ready;
    settle();
  }
  void endDialled(CallEventType type, const std::string& reason, DialFailReason why = DialFailReason::Unknown) {
    if (state_ != ModemState::Dialing) return;
    push(type, 0, reason, why);
    callPhone_.clear();
    state_ = ModemState::Ready;
    settle();
  }

  Clock& clock_;
  bool on_ = false;
  bool goingDown_ = false;
  uint64_t offAtMs_ = 0;
  uint32_t shutdownSeconds_ = 0;
  uint32_t sendSeconds_ = 0;
  std::deque<Outgoing> outbox_;
  ModemState state_ = ModemState::Off;
  std::string operator_ = "Provider";
  int bars_ = 4;
  VoiceStatus voice_ = VoiceStatus::Ready;
  SimStatus sim_ = SimStatus::Ready;
  int volume_ = 4;
  bool volumeSupported_ = true;
  bool asleep_ = false;
  std::deque<SmsMessage> inbox_;
  std::deque<SmsFailure> failures_;
  std::deque<CallEvent> events_;
  std::vector<SentSms> sent_;
  std::string callPhone_;
  uint64_t connectedAtMs_ = 0;
  int failingSms_ = 0;
  std::string failReason_;
  std::map<std::string, std::string> answers_;
  std::string pendingAnswer_;
  bool hasAnswer_ = false;
};
