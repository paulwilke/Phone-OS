// The one file that includes MeshCore (scripts/check_layers.py allows it nowhere else). See MeshCoreRadio.h.
//
// What of MeshCore is used, and why it is enough for a chat node:
//   CustomSX1262 + CustomSX1262Wrapper  the SX1262 on RadioLib and MeshCore's mesh::Radio on top of it
//   BaseChatMesh                         contacts from advertisements, direct and flooded messages, ACKs
//   SimpleMeshTables, StaticPoolPacketManager, ArduinoMillis, StdRNG   the tables, the packet pool, the clocks
// MeshCore's own cipher, contacts and airtime limit are used as they are (D-59).

#include "MeshCoreRadio.h"

#include <Arduino.h>

#include <deque>

#include <board/AirtimeCarry.h>
#include <board/PinMap.h>

#include "Esp32Spi.h"

#include <helpers/AdvertDataHelpers.h>
#include <helpers/ArduinoHelpers.h>
#include <helpers/BaseChatMesh.h>
#include <helpers/SimpleMeshTables.h>
#include <helpers/StaticPoolPacketManager.h>
#include <helpers/radiolib/CustomSX1262Wrapper.h>

static_assert(MeshCoreRadio::kIdentityBytes == PRV_KEY_SIZE + PUB_KEY_SIZE, "the identity is MeshCore's key pair");

namespace {

constexpr size_t kMaxInbox = 16;     // received messages waiting for poll(); the oldest is dropped beyond this
constexpr size_t kMaxPending = 16;   // sent messages waiting for their report
constexpr uint8_t kPacketPool = 16;  // as MeshCore's companion firmware
constexpr unsigned long kLaterThanAnyDelayMs = 3600000;  // MeshCore holds a packet for 32 s at most
// The answer to a node heard for the first time (D-91): after a random pause, so that several phones that hear the
// same newcomer do not all speak at once, and at most one a minute.
constexpr uint32_t kAnswerAfterMinMs = 1000;
constexpr uint32_t kAnswerAfterMaxMs = 5000;
constexpr uint32_t kAnswerEveryMs = 60000;
constexpr uint32_t kNoRealTimeBefore = 1735689600;   // 2025-01-01, older than this firmware's radio

// The board has no clock of its own: the epoch comes from the modem or the receiver and is 0 until then.
// MeshCore wants a time that never goes back and is not 0, so until the real one is known it counts the
// seconds from the first date a clock may be set to. A receiver that has the real time later sees a message
// "from the future" at worst; one with a time of 0 would be ignored.
class DeviceTime : public mesh::RTCClock {
public:
  explicit DeviceTime(Clock& clock) : clock_(clock) {}
  uint32_t getCurrentTime() override {
    const uint32_t epoch = clock_.epochUtc();
    return epoch != 0 ? epoch : Clock::kEarliestEpoch + clock_.uptimeSeconds();
  }
  void setCurrentTime(uint32_t) override {}  // the application's Clock is set by its own sources

private:
  Clock& clock_;
};

// What MeshCore asks of a board; nothing of it applies here (no battery reading, sleep or OTA through it).
class DeviceBoard : public mesh::MainBoard {
public:
  uint16_t getBattMilliVolts() override { return 0; }
  const char* getManufacturerName() const override { return "LilyGo T-Deck Pro MAX"; }
  void reboot() override { ESP.restart(); }
  uint8_t getStartupReason() const override { return BD_STARTUP_NORMAL; }
};

struct Pending {
  std::string peer;
  uint32_t ack = 0;
  unsigned long deadline = 0;  // millis
  bool resolved = false;
  bool confirmed = false;
};

// MeshCore builds its clock and its packet pool once, at the start of its own firmware, and never frees them: the
// pool's packets and queues are allocated with new and have no destructor. A pair for every start of the radio would
// leave about 5 KB of the heap behind each time (16 packets of 260 bytes and their queues), and in the emergency mode
// the radio is switched off and on by hand, for days (D-96). So both are made at the first start and used again.
ArduinoMillis& meshMillis() {
  static ArduinoMillis* millisClock = new ArduinoMillis();
  return *millisClock;
}
StaticPoolPacketManager& packetPool() {
  static StaticPoolPacketManager* pool = new StaticPoolPacketManager(kPacketPool);
  return *pool;
}

// The airtime limit (D-61), see getAirtimeBudgetFactor() below.
constexpr uint32_t kAirtimeFactor = 20;
constexpr uint32_t kAirtimeWindowMs = 3600000;
// Outlives the radio object: the emergency mode switches the radio off and on by hand (D-96).
board::AirtimeCarry airtime(kAirtimeWindowMs / (1 + kAirtimeFactor), kAirtimeFactor);

// The chip's driver, which also knows how long the packet that is out just now has been on the air: MeshCore keeps that to
// itself, and a stop in the middle of a packet must not lose it from the budget (AirtimeCarry::cut).
class MeteredRadio : public CustomSX1262Wrapper {
public:
  using CustomSX1262Wrapper::CustomSX1262Wrapper;
  bool startSendRaw(const uint8_t* bytes, int len) override {
    onAir_ = CustomSX1262Wrapper::startSendRaw(bytes, len);
    startedAt_ = millis();
    return onAir_;
  }
  void onSendFinished() override {
    onAir_ = false;
    CustomSX1262Wrapper::onSendFinished();
  }
  uint32_t onAirMs() const { return onAir_ ? static_cast<uint32_t>(millis()) - startedAt_ : 0; }

private:
  bool onAir_ = false;
  uint32_t startedAt_ = 0;
};

class ChatNode : public BaseChatMesh {
public:
  ChatNode(CustomSX1262Wrapper& radio, mesh::RNG& rng, mesh::RTCClock& rtc, SimpleMeshTables& tables)
      : BaseChatMesh(radio, meshMillis(), rng, rtc, packetPool(), tables),
        radio_(&radio) {}

  void startWith(const mesh::LocalIdentity& id) { self_id = id; }
  // Starts the mesh with this much sending time in the bucket instead of a full one.
  void beginWithBudget(uint32_t budgetMs) {
    window_ = static_cast<unsigned long>(budgetMs) * (1 + kAirtimeFactor);
    begin();
    window_ = kAirtimeWindowMs;
  }
  mesh::LocalIdentity& identityNow() { return self_id; }
  mesh::RTCClock* clock() { return getRTCClock(); }
  unsigned long now() { return _ms->getMillis(); }
  // A packet waits in MeshCore's queue for its time: an ACK, which goes TXT_ACK_DELAY (200 ms) after the message it
  // answers, a message or an advertisement of ours, or a packet the airtime budget or a busy channel holds back.
  // MeshCore's own firmware does not sleep then (`hasPendingWork()` of its examples tests the same count).
  bool sending() const { return _mgr->getOutboundTotal() > 0; }

  // The radio stops: what waits to be sent or read goes back to the pool, for the next start. The packet that is on
  // the air just now cannot be reached and is replaced by a new one.
  void emptyQueues() {
    while (mesh::Packet* p = _mgr->removeOutboundByIdx(0)) _mgr->free(p);
    while (mesh::Packet* p = _mgr->getNextInbound(now() + kLaterThanAnyDelayMs)) _mgr->free(p);
    while (_mgr->getFreeCount() < kPacketPool) _mgr->free(new mesh::Packet());
  }

  std::deque<RadioMessage> inbox;
  std::deque<Pending> pending;
  int rssi = 0;
  bool newcomer = false;  // a chat node was heard for the first time and has not been answered

  void expire() {
    const unsigned long t = now();
    for (Pending& p : pending) {
      if (!p.resolved && static_cast<long>(t - p.deadline) >= 0) {
        p.resolved = true;  // "unconfirmed" is not "lost": we only did not hear an ACK in time
      }
    }
  }

protected:
  // A chat node never repeats what it hears. MeshCore's default is false already; this says it where a change
  // would be noticed, because a repeating child's phone would take the airtime of strangers.
  bool allowPacketForward(const mesh::Packet*) override { return false; }

  // Only chat nodes become contacts: a repeater or a room is not somebody to write to.
  bool shouldAutoAddContactType(uint8_t type) const override { return type == ADV_TYPE_CHAT; }
  // Evict the oldest contact rather than refusing a new one: in an emergency the new stranger is the one in range.
  bool shouldOverwriteWhenFull() const override { return true; }

  // A node heard for the first time does not know us yet and drops what we send it, unread and unanswered. MeshCore's
  // own flag says "new" only for a contact it did not add, so the growing list tells, or the oldest making room.
  void onDiscoveredContact(ContactInfo& c, bool, uint8_t, const uint8_t*) override {
    const int count = getNumContacts();
    if (c.type == ADV_TYPE_CHAT && (count > known_ || replaced_)) newcomer = true;
    known_ = count;
    replaced_ = false;
  }
  void onContactOverwrite(const uint8_t*) override { replaced_ = true; }
  void onContactPathUpdated(const ContactInfo&) override {}

  ContactInfo* processAck(const uint8_t* data) override {
    uint32_t crc;
    memcpy(&crc, data, sizeof(crc));
    for (Pending& p : pending) {
      if (!p.resolved && p.ack == crc) {
        p.resolved = true;
        p.confirmed = true;
        break;
      }
    }
    return nullptr;  // no connection state to update
  }

  void onMessageRecv(const ContactInfo& from, mesh::Packet*, uint32_t, const char* text) override {
    if (inbox.size() >= kMaxInbox) {
      inbox.pop_front();
    }
    RadioMessage m;
    m.peer = from.name;
    m.text = text;
    m.timestamp = clock()->getCurrentTime();  // ours: the sender's clock may be anything
    inbox.push_back(std::move(m));
    rssi = static_cast<int>(lroundf(radio_->getLastRSSI()));
  }

  // Commands, signed messages, remote CLI, requests and channel messages are not served or shown: the radio is
  // a way to write to a person, not a way to configure or query this phone.
  void onCommandDataRecv(const ContactInfo&, mesh::Packet*, uint32_t, const char*) override {}
  void onCLICommandRecv(const ContactInfo&, mesh::Packet*, uint32_t, const char*, char*) override {}
  void onSignedMessageRecv(const ContactInfo&, mesh::Packet*, uint32_t, const uint8_t*, const char*) override {}
  void onChannelMessageRecv(const mesh::GroupChannel&, mesh::Packet*, uint32_t, const char*) override {}
  uint8_t onContactRequest(const ContactInfo&, uint32_t, const uint8_t*, uint8_t, uint8_t*) override { return 0; }
  void onContactResponse(const ContactInfo&, const uint8_t*, uint8_t) override {}

  // The waiting times of MeshCore's own chat example; the ACK window is ours (Pending::deadline), this
  // only has to answer.
  uint32_t calcFloodTimeoutMillisFor(uint32_t airtime) const override { return 500 + 16 * airtime; }
  uint32_t calcDirectTimeoutMillisFor(uint32_t airtime, uint8_t pathLen) const override {
    return 500 + (airtime * 6 + 250) * ((pathLen & 63) + 1);
  }
  void onSendTimeout() override {}

  // The duty cycle (D-61): MeshCore's budget is a bucket that holds one hour's share and refills at
  // 1 / (1 + factor), so a full bucket plus the refill can send twice the share within one hour. 20 gives
  // 4.8 %, and at most 9.6 % in any hour (plus half of one packet MeshCore lets overdraw), under the 10 %
  // of the EU sub-band that LORA_FREQ is in.
  float getAirtimeBudgetFactor() const override { return kAirtimeFactor; }
  // MeshCore fills the bucket from this window when the mesh starts, and caps the refill by it. At the start it is
  // the window whose share is what the last run of the radio left (board/AirtimeCarry.h), afterwards the full hour.
  unsigned long getDutyCycleWindowMs() const override { return window_; }
  // A chat node answers at once; the delays MeshCore uses to space out repeaters do not apply.
  int calcRxDelay(float, uint32_t) const override { return 0; }

private:
  CustomSX1262Wrapper* radio_;
  unsigned long window_ = kAirtimeWindowMs;
  int known_ = 0;
  bool replaced_ = false;
};

}  // namespace

struct MeshCoreRadio::Impl {
  explicit Impl(Clock& c)
      : time(c),
        spi(boardSpi()),
        module(board::pin::kRadioCs, board::pin::kRadioDio1, board::pin::kRadioReset, board::pin::kRadioBusy, spi),
        chip(&module),
        driver(chip, mcBoard),
        node(driver, rng, time, tables) {}

  DeviceTime time;
  DeviceBoard mcBoard;
  SPIClass& spi;
  Module module;
  CustomSX1262 chip;
  MeteredRadio driver;
  StdRNG rng;
  SimpleMeshTables tables;
  ChatNode node;
  mesh::LocalIdentity stored;
  bool haveStored = false;
  bool up = false;
  std::string defaultName;
  std::string nodeName;
  bool answerDue = false;
  bool answered = false;
  unsigned long answerAt = 0;    // millis
  unsigned long answeredAt = 0;  // millis

  // Chat contacts, in MeshCore's order.
  template <typename F>
  void eachChat(F f) {
    ContactsIterator it = node.startContactsIterator();
    ContactInfo c;
    while (it.hasNext(&node, c)) {
      if (c.type == ADV_TYPE_CHAT && !f(c)) {
        return;
      }
    }
  }
  bool find(const std::string& name, ContactInfo& out) {
    bool found = false;
    eachChat([&](const ContactInfo& c) {
      if (name == c.name) {
        out = c;
        found = true;
      }
      return !found;
    });
    return found;
  }
};

MeshCoreRadio::MeshCoreRadio(Clock& clock) : impl_(new Impl(clock)) {}
MeshCoreRadio::~MeshCoreRadio() = default;

std::string MeshCoreRadio::identity() const {
  if (!impl_->up) {
    return std::string();
  }
  uint8_t buf[PRV_KEY_SIZE + PUB_KEY_SIZE];
  const size_t n = impl_->node.identityNow().writeTo(buf, sizeof(buf));
  return std::string(reinterpret_cast<const char*>(buf), n);
}

bool MeshCoreRadio::setIdentity(const std::string& blob) {
  if (blob.size() != PRV_KEY_SIZE + PUB_KEY_SIZE) {
    return false;
  }
  mesh::LocalIdentity id;
  id.readFrom(reinterpret_cast<const uint8_t*>(blob.data()), blob.size());
  impl_->stored = id;
  impl_->haveStored = true;
  return true;
}

bool MeshCoreRadio::begin(const std::string& nodeName) {
  Impl& m = *impl_;
  if (!m.chip.std_init(&m.spi)) {
    return false;
  }
  m.rng.begin(m.driver.getRngSeed());
  if (m.haveStored) {
    m.node.startWith(m.stored);
  } else {
    RadioNoiseListener noise(m.chip);  // slow, and only needed once
    mesh::LocalIdentity fresh(&noise);
    int tries = 0;
    while (tries++ < 10 && (fresh.pub_key[0] == 0x00 || fresh.pub_key[0] == 0xFF)) {  // reserved hashes
      fresh = mesh::LocalIdentity(&noise);
    }
    m.node.startWith(fresh);
  }
  m.node.beginWithBudget(airtime.atStart(m.node.now()));
  m.nodeName = nodeName;
  m.up = true;
  return true;
}

void MeshCoreRadio::end() {
  Impl& m = *impl_;
  if (!m.up) {
    return;
  }
  // The handler only sets a flag of MeshCore's, but a handler of an object that is gone has no business on the line.
  m.chip.clearDio1Action();
  airtime.cut(m.driver.onAirMs());
  m.node.emptyQueues();
  m.up = false;
}

void MeshCoreRadio::loop() {
  Impl& m = *impl_;
  if (!m.up) {
    return;
  }
  m.node.loop();
  airtime.seen(m.node.getRemainingTxBudget(), m.node.now());
  m.node.clock()->tick();
  m.node.expire();
  const unsigned long now = m.node.now();
  if (m.node.newcomer) {
    m.node.newcomer = false;
    if (!m.answerDue) {
      m.answerDue = true;
      m.answerAt = now + m.rng.nextInt(kAnswerAfterMinMs, kAnswerAfterMaxMs);
      if (m.answered && now - m.answeredAt < kAnswerEveryMs)   // elapsed, unsigned: right however long ago it was
        m.answerAt = m.answeredAt + kAnswerEveryMs;
    }
  }
  if (m.answerDue && static_cast<long>(now - m.answerAt) >= 0 && advertise()) {
    m.answerDue = false;
    m.answered = true;
    m.answeredAt = now;
  }
}

bool MeshCoreRadio::hasWork() const { return impl_->up && impl_->node.sending(); }

bool MeshCoreRadio::advertise() {
  Impl& m = *impl_;
  if (!m.up) {
    return false;
  }
  mesh::Packet* pkt = m.node.createSelfAdvert(m.nodeName.c_str());
  if (pkt == nullptr) {
    return false;
  }
  m.node.sendFlood(pkt);
  return true;
}

void MeshCoreRadio::setDefaultPeer(const std::string& name) {
  ContactInfo c;
  impl_->defaultName = impl_->find(name, c) ? name : std::string();
}

bool MeshCoreRadio::ready() {
  Impl& m = *impl_;
  bool any = false;
  if (m.up) {
    m.eachChat([&](const ContactInfo&) {
      any = true;
      return false;
    });
  }
  return any;
}

std::string MeshCoreRadio::defaultPeer() {
  Impl& m = *impl_;
  if (!m.up) {
    return std::string();
  }
  ContactInfo c;
  if (!m.defaultName.empty() && m.find(m.defaultName, c)) {
    return m.defaultName;
  }
  // None chosen: the contact heard most recently, because that is the one known to be in range now.
  std::string best;
  uint32_t seen = 0;
  m.eachChat([&](const ContactInfo& each) {
    if (best.empty() || each.lastmod >= seen) {
      best = each.name;
      seen = each.lastmod;
    }
    return true;
  });
  return best;
}

bool MeshCoreRadio::send(const std::string& peer, const std::string& text) {
  Impl& m = *impl_;
  if (!m.up || text.empty() || text.size() >= MAX_TEXT_LEN || m.node.pending.size() >= kMaxPending) {
    return false;
  }
  const std::string to = peer.empty() ? defaultPeer() : peer;
  ContactInfo c;
  if (to.empty() || !m.find(to, c)) {
    return false;
  }
  uint32_t ack = 0;
  uint32_t window = 0;
  if (m.node.sendMessage(c, m.node.clock()->getCurrentTimeUnique(), 0, text.c_str(), ack, window) == MSG_SEND_FAILED) {
    return false;
  }
  Pending p;
  p.peer = to;
  p.ack = ack;
  p.deadline = m.node.now() + window;
  m.node.pending.push_back(std::move(p));
  return true;
}

bool MeshCoreRadio::poll(RadioMessage& out) {
  auto& inbox = impl_->node.inbox;
  if (inbox.empty()) {
    return false;
  }
  out = std::move(inbox.front());
  inbox.pop_front();
  return true;
}

int MeshCoreRadio::lastRssi() { return impl_->node.rssi; }

bool MeshCoreRadio::pollDelivery(RadioDelivery& out) {
  // In the order of sending: a later message that is already answered waits for the older one.
  auto& pending = impl_->node.pending;
  if (pending.empty() || !pending.front().resolved) {
    return false;
  }
  out.peer = pending.front().peer;
  out.confirmed = pending.front().confirmed;
  pending.pop_front();
  return true;
}

size_t MeshCoreRadio::peerCount() {
  size_t n = 0;
  if (impl_->up) {
    impl_->eachChat([&](const ContactInfo&) {
      ++n;
      return true;
    });
  }
  return n;
}

bool MeshCoreRadio::peerAt(size_t index, RadioPeer& out) {
  size_t i = 0;
  bool found = false;
  if (impl_->up) {
    impl_->eachChat([&](const ContactInfo& c) {
      if (i++ == index) {
        out.name = c.name;
        out.direct = c.out_path_len != OUT_PATH_UNKNOWN;
        // Heard before the device had the time: MeshCore was given a date from 2020 on, which is no age to show.
        out.lastSeen = c.lastmod < kNoRealTimeBefore ? 0 : c.lastmod;
        found = true;
      }
      return !found;
    });
  }
  return found;
}
