# The emergency mode

Code: `src/app/EmergencyMode.{h,cpp}`, with `Profile::emergencyMode` (what it opens), `Connectivity` (the modem and its searches, the radio's start and stop) and `src/boot/EmergencyModeFile.{h,cpp}` (kept on the card); its page is [ui/screen-emergencymode.md](../ui/screen-emergencymode.md). Tests in `test/test_emergency_mode/`. Decision: D-96.

For a disaster in which the mobile network may be gone for days. It is on every device, whatever the parents set, and anybody at the device can switch it on by typing a word. That a child can use it to get round the rules is known and accepted by the owner; nothing is built against it.

## What it opens

One flag, `Profile::emergencyMode`, that the rules themselves ask. It lives in memory only: the settings on the card never carry it, nor a permission it gives.

| Rule | In the mode |
|---|---|
| the radio (`Profile::radioAvailable`) | may be used, also with `features.radio` off; it is switched on and off by hand, without a restart |
| who may be called (`mayCall`) | every number; the phone page has a row to type one |
| who may be written an SMS (`mayWriteTo`) | every number, by the same rule (a name, as an operator or an alert has it, is no number and cannot be answered); the page "To whom?" has a row to type one, and who wrote can be answered |
| who may call and write an SMS (`mayReach`) | everybody; a hidden number rings after the three seconds in which its number could still have come |
| what may be written (`freeText`) | **as the parents set it**: without free text the ready-made messages |
| school time (`schoolTime`) | none |

A stranger's SMS is stored, shown and felt like a contact's. It is never a remote query: the trigger word of a stranger is an ordinary text, and no position is sent.

An SMS stays an SMS and a radio message a radio message (D-93). As there is no school time, a radio message vibrates at every hour (D-95). The airtime limit of the radio holds (D-61), over every switching off and on ([hardware/device.md](../hardware/device.md)).

## The battery

- **The modem** stays on while it has a network. Without one it looks for 90 seconds at the beginning of the mode, is switched off, and looks again **every 30 minutes** (`kEmergencySearchMinutes`), or at the interval the parents set (`[radio] cellular_retry`). A search that finds a network leaves the modem on, so waiting texts arrive and leave. The automatic search can be switched off on the page; a search by hand still goes.
- **Switched off by hand** the modem comes back for each automatic search only, for two minutes with the network it found (`kVisitSeconds`), longer during a call, an SOS or while a text waits or is being sent, and goes off again.
- **While the text of an SOS waits** the modem is not switched off (below). That costs the battery what an SOS without the mode costs it; somebody at the device can still switch the modem off by hand, until the next automatic search or the next SOS.
- **Wi-Fi** is switched off at the beginning. It may be switched on again.
- **The receiver** (GPS) is off unless somebody switches it on; the SOS and the position page still use it when they need it.
- **The radio** does not start by itself with the mode: it is the first row of the page.

## With the SOS

The SOS and the emergency mode are two things: the SOS calls for help, the mode puts the phone into another way of use for days (owner, 2026-12-24). **The SOS is not changed and knows nothing of the mode.** Its text goes by SMS only (D-61) and leaves with the first network; without a network, and where the parents allowed the radio, its radio emergency ([emergency-radio.md](emergency-radio.md)) begins and is ended with "End SOS", in the mode as without it. Only the five taps of school time are not asked for, as there is no school time.

What the two share, the modem and the radio, is settled on the mode's side:

- **The modem.** The text of an SOS leaves as early in the mode as without it. When an SOS begins, the mode switches the modem and the automatic search on, should somebody have switched them off (`EmergencyMode::watchSos`), for every SOS anew, also while the text of an earlier one waits, and also when the file of the mode is read from the card only during the SOS. From the opening of the SOS page until the text has left, the modem looks for a network without a pause (`Connectivity::setSosNeedsModem`), instead of 90 seconds every half hour. One case is different, as it is without the mode: while the SOS holds its own radio emergency (the parents allowed the radio), the modem has only its searches, here those of the mode; after "End SOS" it stays on until the text has left. Both ask `Connectivity` for the searches; they end with the last of the two.
- **A modem on its way off.** The real modem finishes what it is doing before it is off, a search for operators up to two minutes, and takes no order meanwhile. An SOS, a switching on by hand or the end of the mode in that time is carried out as soon as it is off ([connectivity.md](connectivity.md)).
- **The radio.** One that was switched on in the mode runs on when the SOS is ended (`Connectivity::keepRadio`). One that the SOS started ends with it; until then the row "Radio" of the page leads to the SOS page, where "End SOS" is. Ending the mode does not end it either.

## How long it lasts

Until somebody ends it on its page, never by itself: over a restart and an empty battery too. The choices are one line of words in `/emergency-mode.txt` in the root of the card (`on radio modem-off no-search gps`, or `off`), written when something changes and read at the start. A device on which the mode was never used has no such file. The card refuses a read or a write now and then (issue 113): a write is tried again every ten seconds until the card takes it, a read likewise; a missing file is believed only after the listing has left it out three times. What somebody does at the device counts more than a file not read yet.

Ending it stops the radio and the receiver, switches the modem on, and every rule of the parents holds again.

**Texts at the end.** An SMS to a stranger that still waits for a network leaves with the next one: it was accepted while it was allowed, and the end of the mode is often the moment at which the network is back. A draft that was not sent stays a draft; sending it is refused with "Number not allowed" (`AppCore::write`). What strangers wrote stays in the inbox, but cannot be answered any more, and an answer that comes after the end is dropped like every stranger's text ([messaging.md](messaging.md)).

## Not done

A radio message vibrates (D-95) and makes no sound. The device dials 112 like any number, so only while it is registered in its own operator's network ([../security.md](../security.md)).

## Tests

`test_emergency_mode` (EMO-01 to EMO-43; EMO-33 compares the time until the text of an SOS leaves with and without the mode, on a modem that takes its time to switch off and to send), `test_airtime_carry`, `test_profile`, `test_calls`, `test_school_time`, `test_config_loader`, `test_runtime` (typed, kept, started again), the pages in `test_screen_emergency_mode`, `test_screen_home`, `test_screen_phone`, `test_screen_recipient`, `test_screen_number`, `test_screen_compose`, `test_screen_messages`, `test_screen_radio`, and the scenario `emergency-mode` on the card `sim/data-strict`, where the parents closed everything. Not tried on the device.
