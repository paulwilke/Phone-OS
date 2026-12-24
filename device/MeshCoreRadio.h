#pragma once

// RadioLink on MeshCore (D-59): a chat node (companion), never a repeater. MeshCore is fetched by the
// firmware build and included in MeshCoreRadio.cpp only; this header names nothing of it, so the rest of the
// firmware, and the layer check, never see it.
//
// Driven by device/main.cpp (D-62): created when the application asks for the radio, destroyed when the
// emergency ends or the emergency mode's page switches it off (D-96). The airtime budget outlives the object. The radio's rail is never switched (D-79): the caller wakes the chip through the Radio power
// domain and chooses the antenna before begin(), calls loop() on every pass of its main loop, and calls end()
// before it puts the chip back to sleep and destroys the object.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <hal/Clock.h>
#include <hal/RadioLink.h>

class MeshCoreRadio : public RadioLink {
public:
  // The size of the key pair identity() gives and setIdentity() takes (MeshCore's private and public key).
  static constexpr size_t kIdentityBytes = 96;

  explicit MeshCoreRadio(Clock& clock);
  ~MeshCoreRadio() override;
  MeshCoreRadio(const MeshCoreRadio&) = delete;
  MeshCoreRadio& operator=(const MeshCoreRadio&) = delete;

  // The key pair of this node as bytes, to be kept by the caller; empty before begin(). Without a stored one,
  // begin() makes a new identity and the node is a stranger to everybody again after a restart.
  std::string identity() const;
  // A stored key pair, before begin(). False for a blob of the wrong size.
  bool setIdentity(const std::string& blob);

  // Starts the SX1262 on the shared SPI bus (EU settings from platformio.ini) and the mesh. The chip is set up
  // from nothing (RadioLib resets it through its reset line), which is what the cold start of D-79's sleep
  // leaves. False when the chip does not answer; the object then stays not ready and sends nothing.
  bool begin(const std::string& nodeName);

  // Takes the interrupt handler off DIO1 and sends nothing more; the chip itself is put to sleep by the caller.
  void end();

  // Receives, sends from the queue, counts the ACK windows, and announces this node to one heard for the first
  // time (D-91). Cheap when nothing is happening.
  void loop();

  // A packet waits to be sent at a later time (an ACK goes 200 ms after the message it answers). Nothing on the
  // radio's lines announces that time, so the caller must not put the processor to sleep while this holds
  // (device/Sleep.h).
  bool hasWork() const;

  // Announces this node once (an advertisement, flooded, so that nodes in range learn it as a contact).
  bool advertise();

  // The contact messages go to when none is named. An unknown name clears the choice.
  void setDefaultPeer(const std::string& name);

  // RadioLink. Contacts are chat nodes only: repeaters and rooms are not listed.
  bool ready() override;
  std::string defaultPeer() override;
  bool send(const std::string& peer, const std::string& text) override;
  bool poll(RadioMessage& out) override;
  int lastRssi() override;
  bool pollDelivery(RadioDelivery& out) override;
  size_t peerCount() override;
  bool peerAt(size_t index, RadioPeer& out) override;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
