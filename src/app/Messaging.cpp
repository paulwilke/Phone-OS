#include "Messaging.h"

#include <algorithm>
#include <cstdio>

#include "PhoneNumber.h"
#include "SystemEntry.h"
#include "Utf8.h"

namespace {

const char* outcomeText(CommandOutcome o) {
  switch (o) {
    case CommandOutcome::Executed: return "answered";
    case CommandOutcome::Busy: return "busy (a search is running)";
    case CommandOutcome::Disabled: return "refused (remote queries are switched off)";
    default: return "refused";
  }
}

}  // namespace

Messaging::Messaging(Clock& clock, Modem& modem, Power& power, MessageStore& store, const Profile& profile,
                     SchoolTime& school, Notices& notices, Haptic& haptic, Logger& log, DropLog& drops)
    : clock_(clock),
      modem_(modem),
      power_(power),
      store_(store),
      profile_(profile),
      school_(school),
      notices_(notices),
      haptic_(haptic),
      log_(log),
      drops_(drops),
      command_(*this, SmsCommand::Config()) {}

void Messaging::configure(const std::vector<std::string>& triggers) {
  SmsCommand::Config config;
  config.notice = profile_.commandNotice;
  config.enabled = profile_.remoteQueries;
  config.triggers = triggers;
  command_.setConfig(config);
}

// A waiting text leaves by SMS only, so it is work while the modem is on (also during the radio's emergency, D-64)
// and keeps the device awake until it has left; with cellular switched off it cannot leave and is none.
bool Messaging::hasWork() { return !outbox_.empty() && power_.isEnabled(PowerDomain::Cellular); }

bool Messaging::radioUsable() { return radio_ != nullptr && profile_.radioAvailable() && radio_->ready(); }

uint32_t Messaging::record(MsgSource source, MsgDir dir, const std::string& peer, const std::string& text, bool pending) {
  Message m;
  m.time = clock_.epochUtc();
  m.source = source;
  m.dir = dir;
  m.pending = pending;
  utf8::copy(m.peer, sizeof m.peer, peer.data(), peer.data() + peer.size());
  utf8::copy(m.text, sizeof m.text, text.data(), text.data() + text.size());
  return store_.add(m);
}

bool Messaging::poll() {
  bool modemActive = false;
  if (!modem_.sending()) urgentSending_ = false;
  SmsMessage sms;
  while (modem_.pollSms(sms)) {
    modemActive = true;
    handleSms(sms);
  }
  handleRadio();
  handleSendFailures(modemActive);
  flushQueue();
  collectDeliveries();
  return modemActive;
}

void Messaging::handleSms(const SmsMessage& sms) {
  // Only the people of the contact book may write to the child: nobody else is stored, felt or
  // answered, and not even the remote query sees the message (a query comes from an admin, who is
  // in the book anyway). The log line stays so that parents can see that something knocked, and it
  // carries the start of the text, so that they can read what the network or the provider sent
  // (a balance, a tariff, a PIN notice); a flood is one line per sender per ten minutes (DropLog.h).
  // In the emergency mode anybody may write (D-96), and a stranger's text is only that, never a query.
  if (!profile_.mayReach(sms.phone)) {
    drops_.smsDropped(sms.phone, sms.body, profile_.contacts.countryCode());
    return;
  }
  // A query is recognised first and never stored as a message.
  if (profile_.mayReceiveFrom(sms.phone) && command_.handle(sms.phone, sms.body) == SmsCommand::Result::Handled) return;
  record(MsgSource::Sms, MsgDir::In, sms.phone, sms.body);
  // In school time only a parent's message makes itself felt.
  if (profile_.messageVibration && (!school_.active() || profile_.contacts.isAdmin(sms.phone.c_str())))
    haptic_.play(HapticPattern::Message);
}

// A profile without the radio gets no radio messages in the history either: otherwise a
// simulator that always attaches the radio would behave differently from the device, which starts
// it only when the profile allows. **Anybody in range may write** (D-90): the radio runs only when the
// parents allowed it and somebody switched it on, and then whoever answers counts. The name is the one the
// radio reports; anybody within range can give any name (docs/core/messaging.md).
void Messaging::handleRadio() {
  if (radio_ == nullptr || !profile_.radioAvailable()) return;
  RadioMessage msg;
  bool came = false;
  while (radio_->poll(msg)) {
    record(MsgSource::Radio, MsgDir::In, msg.peer, msg.text);
    came = true;
  }
  // Felt like an SMS (D-95), once for what came together. In school time it stays quiet: a name on the radio proves
  // nothing, so nobody there counts as a parent.
  if (came && profile_.messageVibration && !school_.active()) haptic_.play(HapticPattern::Message);
}

void Messaging::handleSendFailures(bool& activity) {
  SmsFailure failure;
  while (modem_.pollSendFailure(failure)) {
    activity = true;
    log_.log("SMS to " + nameOf(failure.phone) + " rejected: " + failure.reason);
    // The reply to a parent's query is invisible to the child, its failure too.
    if (hooks_ && hooks_->smsSendFailed(failure.phone)) continue;
    sysentry::record(store_, clock_.epochUtc(), sysentry::kSmsRejected, failure.phone);
    notices_.set(NoticeKind::SmsRejected);
    haptic_.play(HapticPattern::Failed);
  }
}

void Messaging::recordCommand(const CommandRecord& rec, CommandNotice notice) {
  // The log gets every query, whatever the profile says about visibility.
  log_.log("Remote query from " + (rec.phone.empty() ? std::string("?") : rec.phone) + " (" + nameOf(rec.phone) + "): " +
           outcomeText(rec.outcome));
  if (notice == CommandNotice::Silent) return;

  const bool refused = rec.outcome == CommandOutcome::Unauthorized || rec.outcome == CommandOutcome::Disabled;
  sysentry::record(store_, clock_.epochUtc(), refused ? sysentry::kQueryRefused : sysentry::kLocationQueried, rec.phone);
  if (notice == CommandNotice::Notify) notices_.set(refused ? NoticeKind::QueryRefused : NoticeKind::LocationQueried, rec.phone);
}

bool Messaging::sendSms(const std::string& peer, const std::string& text) {
  return registered() && modem_.sendSms(phone::dialable(peer, profile_.contacts.countryCode()), text);
}

void Messaging::awaitReport(uint32_t seq) {
  // Beyond the limit the oldest is forgotten: without a report it simply stays unconfirmed.
  if (awaiting_.size() >= kAwaitingSize) awaiting_.pop_front();
  awaiting_.push_back(seq);
}

bool Messaging::sendText(const std::string& peer, const std::string& text, bool urgent) {
  // A text the modem would refuse for ever must not sit in the queue keeping the device awake.
  if (peer.empty() || text.empty() || text.size() > kMaxSmsBytes) return false;
  // Not an emergency's either: its other recipients get theirs, and Emergency says for whom it was not taken.
  if (!phone::isNumber(peer, profile_.contacts.countryCode())) return false;

  if (sendSms(peer, text)) {
    urgentSending_ = urgentSending_ || urgent;
    record(MsgSource::Sms, MsgDir::Out, peer, text);
    log_.log("Message sent to " + nameOf(peer) + " (SMS): " + text.substr(0, 60));
    return true;
  }

  // No network: wait until one comes back. Never the radio: it knows no phone numbers, and whoever it reaches is
  // not the one the text is for (D-93).
  if (outbox_.size() >= kOutboxSize + (urgent ? kUrgentPlaces : 0)) {
    notices_.set(NoticeKind::QueueFull);
    return false;
  }
  const uint32_t seq = record(MsgSource::Sms, MsgDir::Out, peer, text, true);
  // An emergency goes before what the child wrote, behind an earlier emergency.
  auto place = outbox_.end();
  if (urgent) place = std::find_if(outbox_.begin(), outbox_.end(), [](const Waiting& w) { return !w.urgent; });
  outbox_.insert(place, {peer, text, seq, urgent});
  log_.log("Message waiting: no network, queued");
  notices_.set(NoticeKind::MessageWaiting);
  return true;
}

bool Messaging::sendRadioText(const std::string& peer, const std::string& text) {
  if (text.empty()) return false;
  if (!radioUsable() || !radio_->send(peer, text)) {
    notices_.set(NoticeKind::RadioUnreachable);
    return false;
  }
  const std::string to = peer.empty() ? radio_->defaultPeer() : peer;
  awaitReport(record(MsgSource::Radio, MsgDir::Out, to, text));
  log_.log("Message sent to " + to + " (radio): " + text.substr(0, 60));
  notices_.set(NoticeKind::MessageSentRadio);
  return true;
}

void Messaging::flushQueue() {
  if (outbox_.empty()) return;

  bool sent = false;
  std::deque<Waiting> kept;
  for (Waiting& w : outbox_) {
    if (sendSms(w.peer, w.text)) {
      urgentSending_ = urgentSending_ || w.urgent;
      store_.markSent(w.seq, MsgSource::Sms);
      sent = true;
    } else {
      kept.push_back(std::move(w));
    }
  }
  outbox_ = std::move(kept);
  // Say that what was waiting is out: the old "waits for network" must not stay on the screen.
  if (sent) notices_.set(NoticeKind::MessageSent);
}

// Reports are matched by position, so a message left awaiting a report of a radio that is gone would take the
// first report of the next one, and the next one's own message would never get any (found in the review of the
// emergency radio: the SOS ended within the ACK window, and a second emergency started a new radio later).
// Unconfirmed is what the radio itself reports when its window runs out without an answer: not lost, only not
// known to have arrived. The reports the old radio has already are taken first, so that none is lost to the change.
void Messaging::setRadio(RadioLink* radio) {
  if (radio == radio_) return;
  collectDeliveries();
  for (uint32_t seq : awaiting_) {
    store_.markDelivered(seq, false);
    log_.log("Message not confirmed by radio: the radio was stopped before it answered");
  }
  if (!awaiting_.empty()) notices_.set(NoticeKind::RadioUnconfirmed);
  awaiting_.clear();
  radio_ = radio;
}

// The reports come in the order of sending, so the oldest awaited message gets the first one.
void Messaging::collectDeliveries() {
  if (radio_ == nullptr) return;
  RadioDelivery d;
  while (radio_->pollDelivery(d)) {
    if (awaiting_.empty()) continue;
    const uint32_t seq = awaiting_.front();
    awaiting_.pop_front();
    store_.markDelivered(seq, d.confirmed);
    log_.log(std::string("Message ") + (d.confirmed ? "delivered by radio: " : "not confirmed by radio: ") + d.peer);
    if (!d.confirmed) notices_.set(NoticeKind::RadioUnconfirmed);
  }
}
