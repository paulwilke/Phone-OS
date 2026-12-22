# Apps built into the firmware, and the voice recorder

Decision D-77. An app is code of the firmware in `src/apps/`, behind a narrow interface, with a build switch and a switch of the parents. Nothing is loaded from the card: the card holds the app's files, not its code.

## The interface

| Part | File | What an app gets |
|---|---|---|
| `apps::Services` | `src/apps/Services.h` | the conditions it must obey (a call, school time, the cable, the battery in mV), the wall clock of the device's zone, a line in the log |
| `apps::Folder` | `src/apps/Services.h` | one folder of the card; names of letters, digits, dot, dash and underscore, at most 40, no leading dot; never a path. The book reader's folder takes names of any language with blanks (`Folder::Names::Unicode`, D-83, [reader.md](reader.md)) |
| `apps::View` | `src/apps/AppView.h` | a page in the device's frame (`ui::AppHostScreen`): drawing in the content area, the soft keys, keys and taps, entering and leaving, whether the device stays awake, a title for the status bar (`statusTitle`, the reader's) |
| `Sound` | `src/hal/Sound.h` | the microphone and the speaker of the codec, as samples |

An app gets no `AppCore`: it cannot dial, send a text, start an SOS or change a setting. `scripts/check_layers.py` follows every include of a file of `src/apps/` to its end and refuses one that reaches `src/app/`, `src/config/`, `src/web/`, `src/boot/`, `src/board/` or `src/drivers/`; `src/ui/` may include `src/apps/AppView.h` and nothing else of `src/apps/`. The firmware wires an app in `src/boot/Runtime` (`AppServices` fills in the conditions from the core; the battery is read at most every five seconds) and passes the device's parts in `boot::Capabilities`.

**Build switch.** `-D PHONE_OS_APP_RECORDER=0` leaves the recorder out of the firmware (`src/apps/Apps.h`); the default build has it. It costs about 34 KB of flash.

**The crash lock.** While an app's page is open, the firmware keeps a marker in memory that survives a restart (`RTC_NOINIT`, `device/main.cpp`). A start after a crash or the watchdog (D-76) with the marker set switches the app off in `settings.toml` (`config::switchOffApp`, only the line `enabled` of its section changes) and logs "Recorder: switched off, its page was open when the firmware failed; the parents switch it on again". When the card does not answer at that start, the mark is kept and the lock tried again at the next start that is not a power cut (D-83).

## The voice recorder

Code: `src/apps/recorder/Recorder.{h,cpp}` (the logic), `RecorderView` (the page, [../ui/screen-recorder.md](../ui/screen-recorder.md)), `Wav.h` (the file format); the sound on the device is `device/Esp32Sound.h` with `src/board/Es8311.{h,cpp}`, `SpeakerRoute.h` and `SpscRing.h`.

**Settings** (`settings.toml`, Basics tab of the parents' page):

| Key | Default | What it does |
|---|---|---|
| `[recorder] enabled` | `false` | the tile on the child's page |
| `[recorder] longest_minutes` | `120` (10 to 480) | where a nonstop recording ends |

**The rules.** "Record a minute" ends after a minute; each press or tap adds one. "Record nonstop" runs until Stop, at most `longest_minutes`, in files of ten minutes without a gap. Nothing starts and a running recording or playback ends on: a call (ringing, dialling or connected), school time, a battery below 3500 mV without the cable (no start below 3600 mV), a card with less than 8 MB free, a card that refuses a write twice a second apart (once is tried again with the samples kept: seen on the device on 2026-12-18 while the modem registered), a microphone that stops. What was recorded is kept and the list says how it ended. At most 100 recordings; the recorder never deletes one by itself. A delete the card refuses leaves the recording where it is, and the list says so, so that the child tries again (seen on the device on 2026-12-18, once in eleven deletes; issue 109). A playback ends the same way and by its end.

**The files.** `/memos/YYYYMMDD-HHMMSS.wav` in the device's local time ("-2" when two start in the same second), `memo-NNNN.wav` without a clock. WAV, PCM, 16 kHz, 16 bit, mono: 32,000 bytes a second, about 1.9 MB a minute and 115 MB an hour. The card is written in pieces of 16 KB, and the header's lengths at the end; a recording a restart cut short gets its length at the next start (`Recorder::repair`).

**The sound on the device.** The ES8311 codec at I2C 0x18; I2S port 0 as master with MCLK 38 (256 x 16 kHz), BCLK 39, LRCK 18, data out 40, data in 17; the microphone's samples come on both slots. A task of its own on core 0 moves the samples between I2S and a ring buffer of 8 seconds in PSRAM; the loop writes the card. The speaker is switched by the expander (`kAudioSelect`): `SpeakerRoute` gives it to the codec only while no call holds it, and the modem's wish always wins. While a recording or a playback runs, the processor does not sleep; the modem still may. The codec's ADC clicks at full scale for about 300 ms when it starts (measured on the device on 2026-12-18), so the first 400 ms of a recording are read and dropped in the task; a recording that goes on into a new file keeps the codec running and drops nothing.

**Loudness** (D-78). The microphone runs at +6 dB of ADC volume over Espressif's 0 dB: at 0 dB, speech a hand away came out about 20 dB under full scale (a per-second RMS of 150 to 1300, peaks per tenth of a second mostly 512 to 4095, measured on the device on 2026-12-20), and at the codec's 0 dB the speaker was only well heard held to the ear (the owner). +6 dB clips only the loudest moments: one tenth of a second in two minutes had reached 31211. A playback has the volume of a call, 0 to 7, with the gains -24, -18, -12, -6, 0, +6, +12 and +16 dB on the codec's DAC; it starts at 6 (+12 dB) and keeps a change until the device restarts. The microphone of the recorder is the codec's, at the top of the device (it sounded best spoken into there); the modem has a microphone of its own for calls, which the recorder cannot reach.

**A card that refuses a read.** About one read in thirty was refused on the device on 2026-12-20, each answered at the next try. A playback tries a refused read again on the next passes, with up to 8 s in the buffer, and ends only when the card gives nothing for 2 s; the header is read up to three times, so that a refusal does not call a good recording bad.

**Fetching the recordings.** Never over the mobile network. On the parents' page: Files, the folder `memos`, Download (the page reads the file in pieces of 12 KB, byte for byte). From a computer: `python3 scripts/memos.py list` and `python3 scripts/memos.py pull [--to <folder>] [--delete]`, over Wi-Fi with `--url http://<address>` or over the cable with `scripts/webbridge.py` running (the default). Both need the parents' password; `--delete` deletes on the device only what arrived whole.

**What it does not protect.** The recordings are plain files on the card like everything else ([../security.md](../security.md)). Recording other people without their consent can be against the law (in Germany section 201 StGB); the parents' help text says so.

## Tests

`test_recorder` (the logic, 30 tests), `test_screen_recorder` (the page), `test_sound_board` (the codec's start, the speaker route, the ring buffer with two threads), `test_app_switch` (the crash lock's text change), `test_check_layers` (an app cannot reach the core, not even through the ui), `test_screen_home` (the tile), the page test (the download), `test/test_device_tools/test_memos.py`, the scenario `sim/scripts/voice-recorder.txt`. Not host-tested: `device/Esp32Sound.h` (with the dropped start) and the crash lock's marker, which need the chip.
