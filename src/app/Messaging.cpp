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

// A queued text that may take the radio can leave when the radio is usable; one that is cellular only needs
// the modem. With the modem on (also during the radio's emergency, D-64) a queued text is work and keeps the
// device awake until it has left; with cellular switched off by the child, a text that cannot leave is none.
bool Messaging::hasWork() {
  if (outbox_.empty()) return false;
  if (power_.isEnabled(PowerDomain::Cellular)) return true;
  if (!radioUsable()) return false;
  for (const Waiting& w : outbox_)
    if (!w.cellularOnly) return true;
  return false;
}

bool Messaging::radioUsable() { return radio_ != nullptr && profile_.radioAllowed && radio_->ready(); }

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
  if (!profile_.mayReceiveFrom(sms.phone)) {
    drops_.smsDropped(sms.phone, sms.body, profile_.contacts.countryCode());
    return;
  }
  // A query is recognised first and never stored as a message.
  if (command_.handle(sms.phone, sms.body) == SmsCommand::Result::Handled) return;
  record(MsgSource::Sms, MsgDir::In, sms.phone, sms.body);
  // In school time only a parent's message makes itself felt.
  if (profile_.messageVibration && (!school_.active() || profile_.contacts.isAdmin(sms.phone.c_str())))
    haptic_.play(HapticPattern::Message);
}

// A profile without the radio gets no radio messages in the history either: otherwise a
// simulator that always attaches the radio would behave differently from the device, which starts
// it only when the profile allows. **Only the configured peer may write** (`[radio] peer`): a message
// from any other name is dropped like a stranger's text (logged, counted for the summary, never stored
// and never unread), and with no peer configured no radio message is accepted. **During the radio's
// emergency (D-62) the rule is off**: a message from anybody is stored unread, so that the child can read
// and answer a stranger in range. The name is compared as
// the radio reports it, exactly: the radio's name for a sender can be spoofed within range, and that is
// what this rule trusts (docs/core/messaging.md).
void Messaging::handleRadio() {
  if (radio_ == nullptr || !profile_.radioAllowed) return;
  RadioMessage msg;
  while (radio_->poll(msg)) {
    const bool emergency = emergency_ != nullptr && emergency_->active();
    if (!emergency && (profile_.radioPeer.empty() || msg.peer != profile_.radioPeer)) {
      drops_.radioDropped(msg.peer, msg.text, profile_.radioPeer);
      continue;
    }
    record(MsgSource::Radio, MsgDir::In, msg.peer, msg.text);
  }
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

// Cellular first, then the radio. The radio has no phone numbers, only contact names: the
// recipient is the radio's own default contact, so none is passed.
bool Messaging::deliver(const std::string& peer, const std::string& text, bool cellularOnly, MsgSource& path) {
  if (registered() && modem_.sendSms(phone::dialable(peer, profile_.contacts.countryCode()), text)) {
    path = MsgSource::Sms;
    return true;
  }
  if (!cellularOnly && radioUsable() && radio_->send(std::string(), text)) {
    path = MsgSource::Radio;
    return true;
  }
  return false;
}

void Messaging::awaitReport(uint32_t seq) {
  // Beyond the limit the oldest is forgotten: without a report it simply stays unconfirmed.
  if (awaiting_.size() >= kAwaitingSize) awaiting_.pop_front();
  awaiting_.push_back(seq);
}

bool Messaging::sendText(const std::string& peer, const std::string& text, bool cellularOnly, bool urgent) {
  // A text the modem would refuse for ever must not sit in the queue keeping the device awake.
  if (peer.empty() || text.empty() || text.size() > kMaxSmsBytes) return false;

  MsgSource path = MsgSource::Sms;
  if (deliver(peer, text, cellularOnly, path)) {
    const uint32_t seq = record(path, MsgDir::Out, peer, text);
    if (path == MsgSource::Radio) {
      awaitReport(seq);
      notices_.set(NoticeKind::MessageSentRadio);
    }
    log_.log("Message sent to " + nameOf(peer) + (path == MsgSource::Radio ? " (radio): " : " (SMS): ") + text.substr(0, 60));
    return true;
  }

  // No path: wait until one comes back.
  if (outbox_.size() >= kOutboxSize + (urgent ? kUrgentPlaces : 0)) {
    notices_.set(NoticeKind::QueueFull);
    return false;
  }
  const uint32_t seq = record(MsgSource::Sms, MsgDir::Out, peer, text, true);
  // An emergency goes before what the child wrote, behind an earlier emergency.
  auto place = outbox_.end();
  if (urgent) place = std::find_if(outbox_.begin(), outbox_.end(), [](const Waiting& w) { return !w.urgent; });
  outbox_.insert(place, {peer, text, seq, cellularOnly, urgent});
  log_.log("Message waiting: no network and no radio, queued");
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

  size_t sent = 0, viaRadio = 0;
  std::deque<Waiting> kept;
  for (Waiting& w : outbox_) {
    MsgSource path = MsgSource::Sms;
    if (deliver(w.peer, w.text, w.cellularOnly, path)) {
      store_.markSent(w.seq, path);
      ++sent;
      if (path == MsgSource::Radio) {
        awaitReport(w.seq);
        ++viaRadio;
      }
    } else {
      kept.push_back(std::move(w));
    }
  }
  outbox_ = std::move(kept);
  // Say that what was waiting is out: the old "waits for network" must not stay on the screen.
  if (viaRadio) notices_.set(NoticeKind::MessageSentRadio);
  else if (sent) notices_.set(NoticeKind::MessageSent);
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
