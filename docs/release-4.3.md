# Release 4.3

Version 4.3.4 of Phone OS (4.3.0: the first app built into the firmware, the voice recorder, off until the parents switch it on; 4.3.1: the recorder says when the card refused to delete a recording; 4.3.2: the playback's volume control, 6 dB louder recordings, a playback that survives a hesitating card; 4.3.3: a refused read at the start no longer overwrites the parents' settings; 4.3.4: the card no longer refuses now and then, because the radio chip keeps its supply and sleeps). What changed is in [../CHANGELOG.md](../CHANGELOG.md). Everything about 4.2 that this page does not change ([release-4.2.md](release-4.2.md)) stays, 4.2.12 included.

## What changes for the parents

- **A voice recorder the parents can switch on** (D-77, issue 98). On the parents' page, Basics, **Voice recorder**: off by default. Switched on, the child has a tile **Recorder**. **Longest recording (minutes)** is where a nonstop recording ends (120 by default).
- **The recordings stay on the card.** Fetch them on the parents' page (**Files**, folder `memos`, **Download**) or with `python3 scripts/memos.py pull` over Wi-Fi or the USB cable ([apps/recorder.md](apps/recorder.md)). The device never sends them over the mobile network. A minute is about 1.9 MB.
- **Download on the Files tab reads the whole file, byte for byte.** It read the first 12 KB of a file as text before.
- **The law.** Recording other people without their consent can be against the law (in Germany section 201 StGB); the help text on the page says so.

## What changes for the child

- **The card no longer refuses now and then while the phone runs** (4.3.4, D-79): a recording, a delete or a playback no longer fails at random. The unused radio chip was switched off on the card's bus and disturbed it; it now keeps its supply and sleeps. The settings once not read at a start (issue 113) are not explained by this: the radio was still powered then. The retries of 4.3.3 guard that read.
- **The settings stay the parents'** (4.3.3): if the card does not give `settings.toml` at the start, the phone runs on its defaults until the next restart, but never saves over the file. The same holds after the parents saved on their page. The page shows an error instead of a form when the card does not answer.
- **The volume while a recording plays** (4.3.2): **Quieter** and **Louder**, or the keys Up and Down, as in a call. A playback starts loud and plays to its end even when the card hesitates.
- **A delete that did not work is said** (4.3.1, issue 109). If the card refuses to delete a recording, the list says "The recording could not be deleted. Please try again."; the recording stays listed.
- **Recorder** (when switched on): **Record a minute**, a press or a tap for one more; **Record nonstop** until **Stop**. The recordings are listed to play and to delete after a question. Not during school time; a call, the lock and leaving the page end a recording and keep what was recorded ([ui/screen-recorder.md](ui/screen-recorder.md)).

## What was checked, and where

| Kind | What | Where |
|---|---|---|
| Tested on the host | the recorder's rules (a minute, a minute more, nonstop in files of ten minutes, the call, school time, the battery, the card, the hundred recordings, the repair after a restart, the playback), the page in every language, the tile, the crash lock's change of `settings.toml`, the layer check that an app cannot reach the core, the page's download in pieces, `scripts/memos.py`; each with a counter-check where it matters | `pio test -e native`, `test/test_web_page`, `test/test_device_tools/test_memos.py`, `test/test_check_layers` |
| Run in the simulator | the scenario `voice-recorder.txt`: a minute and one more, nonstop, a call in the middle, leaving the page, a playback, deleting | `pio run -e sim` |
| Compiled | the firmware with and without the recorder (`-D PHONE_OS_APP_RECORDER=0`) | `pio run -e device` |
| Verified on the device | the sound path on 2026-12-17 (a throwaway probe: a tone out and back, a recording played); the recorder itself not yet (open point 49) | [decisions.md](decisions.md) D-77 |

## What the owner tries on the device

For 4.3.4 (open point 51): after the start `system.log` says "Radio: asleep, its supply stays on". Record five minutes and play them to the end; the log has no "Recorder: the card ..." line, and after a day no "SD card: gone".

For 4.3.2: record a minute and play it; at the start level (six boxes) and at Louder, is it loud enough, and do the loudest words crackle? Quieter and Louder, and the keys Up and Down, change it while it plays. A recording of a minute plays to its end.

For 4.3.0: switch the recorder on (page, Basics); the tile **Recorder** appears after the restart. Record a minute and add one; record nonstop and stop it; fetch both on the page and play them on a computer; play one on the device; a call during a recording (open point 49).
