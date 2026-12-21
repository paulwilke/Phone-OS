# The device: the firmware's platform code

Code: `device/` (the firmware's counterpart of `sim/`), the testable board logic in `src/board/`, the scripted buses in `testing/fakes/` (`FakeI2cBus`, `FakeGpio`, `FakeUartPort`, `FakeDelay`); tests in `test/test_pin_map/`, `test/test_board_fakes/`, `test/test_power_up/`. Hardware lessons that the code must honour: [hardware-lessons.md](hardware-lessons.md).

## Where what lives

| Place | Holds | May include |
|---|---|---|
| `src/board/` | everything about the board's chips that can run on a laptop: the pin map, the seams to the buses and pins, register decoding, start-up sequences | `src/board/`, `src/hal/`, `src/drivers/` |
| `device/` | only the implementations of the seams on the processor's peripherals and `main.cpp` | `src/` and the Arduino and ESP32 headers |
| `testing/fakes/` | scripted implementations of the seams | the seams |

`src/` never includes `device/`, and no file under `src/` names Arduino or an ESP32 header; `device/` never includes `sim/` or `testing/`; nothing includes MeshCore except `device/MeshCoreRadio.cpp`, the one adapter (D-59). The wiring of the whole firmware is in [device-console.md](device-console.md). `scripts/check_layers.py` checks all of it, and `test/test_check_layers/test_check.py` runs the checker on small trees that break each rule, so a rule that stops firing is noticed.

Two small helpers of `device/` are not seams: `device/SerialLog.h` writes a line of the event log to the USB console (the card's log, `SdEventLog`, hands it every line, and a start line that comes before the card goes to it directly), and `device/Esp32Heap.h` gives the free heap and the largest free block for log lines that look for a squeeze (the loading of the web catalogs, the Wi-Fi's link detail).

The rule behind the split: **a bug found on the device gets a host test.** The hardware is reached only through four small seams, so what is above them is tested against a scripted chip.

| Seam | Header | Device implementation | Fake |
|---|---|---|---|
| I2C bus | `src/board/I2cBus.h` | `device/Esp32I2cBus.h` | `FakeI2cBus`: each chip is a file of byte registers; an address nobody added does not acknowledge; refused writes; a log with the time of every transaction |
| serial port | `src/board/UartPort.h` | with the drivers that use it | `FakeUartPort` |
| processor pins | `src/board/Gpio.h` | `device/Esp32Gpio.h` | `FakeGpio` |
| waiting | `src/board/Delay.h` | `device/Esp32Delay.h` | `FakeDelay` (adds up instead of waiting) |

## The pin map

`src/board/PinMap.h` is the one place for GPIO numbers, I2C addresses and expander legs. Three traps are pinned by `test_pin_map`: the modem's UART lines are named from the modem's side in the schematic and cross on the processor's side; the expander's legs are numbered in sequence (the manufacturer's `P10` is leg 8, the audio switch `P12` is leg 10); the charger is at 0x6A on newer boards and at 0x6B on older ones.

## The start-up order

The first line on the card after `SD card: ready` says why the processor started (`board::ResetCause`, D-76): `Boot: started after the supply came on`, `... after a restart by the firmware` (the console, a new configuration, a flash), `... after a crash of the firmware`, `... after the watchdog`, `... after the supply sagged too low (brownout)`. After `Boot: the runtime runs` the loop is under the task watchdog: a pass that takes longer than 30 s restarts the device.

`board::powerUp()` (`src/board/PowerUp.cpp`) brings the board up: the expander first (all legs outputs, then the boot state `0x9E`/`0x02`, in which the modem is off and the resets are released), the front light off, the touch reset held low for 20 ms and given 50 ms to settle, the keyboard reset the same, the boot button as an input, the SPI's MISO with a pull-up, and the three wake lines (the keyboard's interrupt, the touch chip's, the modem's ring line) with the processor's pull-ups, so that an open-drain line idles high (decision D-34: without them the keyboard's and the ring line read low before every sleep of a night, and no sleep lasted). An expander that is silent at the first probe is asked once more after `kExpanderRetryMs` (100 ms; [D-75](../decisions.md), open point 50); `powerUp()` reports whether it answered and at which try, and the start writes "Board: expander answers", "answers at the second try" or "silent at two tries: modem, radio, receiver and motor stay off" to the card and the console. Without an answering expander nothing behind it is touched and the processor's own pins are still set.

## Building

```sh
pio run -e device      # the firmware, compile-only; CI does the same
```

The board is PlatformIO's own `esp32-s3-devkitc-1`, set in `platformio.ini` to what the T-Deck Pro MAX has (ESP32-S3, 16 MB QIO flash, 8 MB QSPI PSRAM, USB serial on the processor's own port); the partition table is the core's default. **A build is not a test, and a test on the host is not a test on the device:** everything about behaviour on the device stays "not verified" until the owner's checklist ([bring-up.md](bring-up.md)) says otherwise. Flashing is the owner's decision.

## The console and the serial port

The console is the processor's own USB port. **Opening the serial port from a computer resets the ESP32**, which is why a tool that reads the logs restarts the device, and the firmware never waits for a computer to open the port: it writes whether or not anybody listens.

## The LoRa radio

`RadioLink` has one device implementation, `device/MeshCoreRadio.{h,cpp}`, on MeshCore as it is (D-59): a chat node that never repeats a packet (`allowPacketForward` is false), with MeshCore's own cipher, contacts and airtime limit. The `device` environment fetches MeshCore at one pinned commit through `lib_deps` (with RadioLib, Crypto, RTClib, Melopero RV3028 and CayenneLPP, which its `library.json` asks for); nothing of it is stored here, the other environments do not fetch it, and `scripts/check_layers.py` fails on an include of it anywhere but in `MeshCoreRadio.cpp`. The chip is the SX1262 on the shared SPI bus (`boardSpi()`, chip select, reset, DIO1 and BUSY from `src/board/PinMap.h`), at MeshCore's EU narrow setting of 869.618 MHz, 62.5 kHz, SF 8, coding rate 4/5, 22 dBm, with an airtime factor of 20 (D-61: MeshCore's budget can spend two hours' share in one, so at most 9.6 % of any hour on air, under the 10 % of the sub-band). The setting is for Europe only (the 869.4 to 869.65 MHz sub-band); the emergency radio ideally uses a LoRa antenna screwed on for it (owner, 2026-11-04; the radio page says so), not only the antenna the device came with. MeshCore has a board variant for the T-Deck Pro and none for the Pro MAX; the chip's values (DIO2 as antenna switch, TCXO 2.4 V on DIO3, current limit 140 mA, boosted receive gain) are those of Meck's variant for the MAX, whose pins are the ones in `src/board/PinMap.h`.

Contacts are the chat nodes heard in advertisements (repeaters and rooms are not listed); a sent message gets one report in the order of sending, confirmed by the ACK or unconfirmed when MeshCore's window runs out. **Start and stop.** `device/main.cpp` creates the adapter only when the application asks for the radio (`takeRadioStartRequest()`: the SOS without a mobile network, D-62, or the radio page where the profile allows it) and destroys it on `takeRadioStopRequest()`; nothing runs in between that is not asked for. **The radio's rail is never switched** (D-79): the expander's boot state `0x9E` sets it, and a chip without supply on the shared bus disturbed the SD card; between two uses the chip sleeps (`board::RadioChip`, put to sleep at every start of the firmware). Starting it: the `Radio` power domain wakes the chip (its chip select falls, BUSY low is awaited), the antenna switch (leg `kRadioAntenna` of `src/board/PinMap.h`, high is the internal antenna, as in the boot state) is set (a switch that does not answer keeps the boot state), the stored identity is read, and `begin()` sets the chip up afresh: RadioLib pulls its reset line (GPIO 4) low and high, waits for BUSY before every command and configures it from nothing, because the sleep of D-79 is a cold start that keeps no setting. The node then advertises itself once and every ten minutes while it runs (MeshCore delivers a message only from a node it knows, so a stranger can write only after the advertisement). `loop()` runs at every pass of the main loop. Stopping it: the application lets go, the adapter takes its handler off DIO1 and is destroyed, and the `Radio` domain puts the chip to sleep (SetSleep, the same command as at the start). `PowerCoordination` keeps the domain awake while a radio is attached and asleep otherwise, so a sleep that failed at the stop is tried again at the next pass. A chip that does not wake is tried all the same, because the reset of `begin()` brings up any chip that can work at all. If it does not answer `begin()`, the object is dropped, the chip is put back to sleep and the application ends the emergency (`radioStartFailed()`), so that save mode does not stay on without a radio. Two limits come with MeshCore as it is: its airtime budget starts full at every start of the radio, so an SOS ended and started again within the hour can put more than a tenth of that hour on air; and it never frees its packet pool, about 5 KB of memory per start of the radio, given back by the next restart (open point 9).

**The shared bus.** RadioLib is handed the one `SPIClass` of `boardSpi()` and never starts or ends it (it does that only for a bus of its own); every command is one transaction (`beginTransaction`, its chip select low and high, `endTransaction`) at 2 MHz, as the card's and the display's are each one transaction with their own chip select. Everything on the bus runs in the loop task; the only other task, the sound's on core 0, never touches the card, and MeshCore's interrupt handler only sets a flag. So a radio command never comes between the parts of a card transfer, and the bus's own lock (taken by `beginTransaction`) would keep them apart if that changed.

**The processor's sleep.** MeshCore learns of a received packet (and of a sent one) only from the rising edge of DIO1. A light sleep wakes on levels only, an edge during it is not reliably seen, and a missed edge is never repeated: the line stays high until the packet is read, so the radio would stay deaf. While the radio runs, `lightSleep()` therefore arms DIO1 as a wake line on its high level, does not sleep while the line is high already, and after the wake puts the edge back with the interrupts held, so that the handler runs once for the level that woke it (the way of MeshCore's own `ESP32Board::sleep()`).

**The identity** (the key pair, 96 bytes) is kept as hex in `/radio-identity.txt` in the root of the card, plain text like everything on it (D-55), and read at every start of the radio, with up to three tries (`src/board/RadioIdentity.{h,cpp}`, tested in `test_radio_identity`). A new one is made and stored only where the card has no such file, or one that is not a key pair. A file the card lists but did not give is never written over, the lesson of issue 113: the radio then runs with a new key pair until the next start and says so in the log, and the file keeps the old one. The contacts are **not** kept: the adapter offers no way to store them, so after a restart the nodes are heard again from their advertisements. The file holds a private key: a card that is handed on carries it.

**Unverified on the device:** that the chip wakes from the sleep of D-79 and answers `begin()`, that the card keeps working while the radio runs, that the sleep of the processor (light sleep up to two seconds) loses no packet with DIO1 as a wake line, the advertisement, the message, the acknowledgement, the chip asleep again after the stop.

**Compiled, host-tested for the application side, not verified on the device:** `pio run -e device` builds the adapter and the start from `device/main.cpp`; the application's emergency is covered by `test_emergency_radio` and the scenario `radio-emergency`; whether the chip answers, whether an advertisement is heard, whether a message arrives and is confirmed have not been tried.
