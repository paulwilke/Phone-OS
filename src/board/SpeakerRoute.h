#pragma once

// The one owner of the speaker's two expander legs (D-77): `kAudioSelect` (high: the modem's sound, low: the
// codec's) and `kAmplifier`. The modem and the codec only say whether they want the speaker; this decides.
//
// **The modem always wins.** In one loop pass the modem is polled before the app learns of a call: the modem
// takes the speaker for the call, and only afterwards does the voice recorder stop its playback. If the codec's
// "done" switched the amplifier off, the call would be silent. So the codec's wish counts only while the modem
// does not want the speaker, and giving it up never touches the legs the modem holds.
//
// The two microphones are separate (the schematic: one at the modem, one at the codec), so recording does not
// need the speaker and does not ask for it.

#include <cstdint>

#include "PinMap.h"
#include "Xl9555.h"

namespace board {

class SpeakerRoute {
public:
  explicit SpeakerRoute(Xl9555& expander) : expander_(expander) {}

  // The modem's sound for a call; false when the expander refused a leg.
  bool modem(bool wanted) {
    modem_ = wanted;
    if (wanted) return both(leg::kAudioSelect, true, leg::kAmplifier, true);
    if (codec_) return set(leg::kAudioSelect, false);  // the amplifier stays on for the codec
    return both(leg::kAmplifier, false, leg::kAudioSelect, false);
  }

  // The codec's sound for a playback; a wish only, while the modem has the speaker.
  bool codec(bool wanted) {
    codec_ = wanted;
    if (modem_) return true;  // the call keeps both legs
    if (wanted) return both(leg::kAudioSelect, false, leg::kAmplifier, true);
    return set(leg::kAmplifier, false);
  }

  bool modemHasIt() const { return modem_; }
  // The codec can be heard: it wants the speaker and no call has it.
  bool codecHasIt() const { return codec_ && !modem_; }

private:
  bool set(uint8_t leg, bool high) { return expander_.set(leg, high); }
  // Both legs in this order, the second even when the first was refused.
  bool both(uint8_t first, bool firstHigh, uint8_t second, bool secondHigh) {
    const bool a = set(first, firstHigh);
    const bool b = set(second, secondHigh);
    return a && b;
  }

  Xl9555& expander_;
  bool modem_ = false;
  bool codec_ = false;
};

}  // namespace board
