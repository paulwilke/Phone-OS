# The device check

A walk-through at the desk, in this order, that shows that everything a family relies on still works on the device: before the phone is handed to the child, and after an update. It is written for firmware 4.4.1. The steps need about 20 minutes; the optional ones add about 10, and the log read at the cable (Block B) 5 more. The German version is [de/geraetecheck.md](../de/geraetecheck.md); this English one is the reference. The longer acceptance test, with a column for the date and the result, is [de/abnahmetest.md](../de/abnahmetest.md).

Every quoted screen text is in the English catalogs (`lang/en.toml`, `lang/web/en.toml`); on a device set to another language the same place shows that language's words. Every quoted log line is in `src/` or `device/`. When a later version changes a step, change the step in the same pull request.

## Before you start

1. **The parent's phone.** Its number is a contact with the role **Parent** and the box **SOS** ticked (tab **Contacts** of the parents' page). It is the phone you hold during the check.
2. **Everybody else who is ticked SOS** is told that a test text may arrive (needed only for the optional step 5b).
3. **Parent tools on** (`[features] parent_tools`, tab **Basics**, "Parent tools"): without them there is no **Status** and no **Wi-Fi** tile. If the child is not meant to see them, step 10 switches them off again.
4. **Not in school time**, and no school-time window that starts within the next half hour.
5. **Battery above 20 %**: below it Wi-Fi is refused ("Battery too low for Wi-Fi").
6. **The web password** at hand (it is in `secrets.toml` on the card). It is never written into notes or into this repository.
7. **Paper, or a notes file outside the repository**: for each step "ok" or what you saw. Notes and logs hold phone numbers and stay outside the repository.

How the device is used: **↵ twice** unlocks ("Press ↵ twice to unlock"); **Back** on the home screen locks. The first page of the home screen holds Phone, Text, SOS, Inbox, Light, Recorder (when it is switched on) and the power symbol; the second page holds Network, GPS, Clock, Settings, Motion, Tests, Wi-Fi and Status. A tap on the right half of the strip under the tiles shows the second page, on the left half the first.

## Block A. At the desk

### 1. Start and version

*Do:* switch the device on with the small switch on the right of the case.
*Must happen:* the start picture says "Phone OS", "T-Deck Pro MAX" and "Version 4.4.1". Then the lock screen shows the network's name and, within about a minute, "Connected" (not "Not connected").
*Then:* unlock, second page, tile **Status**. The page says "Firmware: 4.4.1", "Child: Alex" (your child's name), "Contacts: <n>" (as many as you entered) and "Remote queries: in the history" (or what you chose). There must be **no** line "Configuration: 1 problem" (or "problems"): it would mean that the card was not read as written. Do not press Enter on this page: it steps through the visibility of remote queries.

### 2. Language

*Do:* second page, tile **Settings**. The page **Options** has the box **Language**; press Enter on it. The page **Language** says "Now: English" (the language in use) and lists every language by its own name: English, Deutsch, Français, Čeština, Slovenčina. Choose another one.
*Must happen:* the device changes at once and goes back to the page **Options**, which is in the new language (issue 112). Back to the home screen: the tiles are in that language. Go to the page again and choose the child's language.
*Note:* change the language here and not later. A change made after a save on the parents' page (step 8) and before the next restart is kept only until that restart, and the log says so with a `config:` line (issue 113, as intended).

### 3. Calls

*Call a parent.* First page, tile **Phone**: "Whom to call?" with the names of the call buttons. Choose the parent. The page says "Calling ...", then, when the parent answers, "In call". Speak both ways. Press **Louder** and **Quieter** (or the keys ▲ and ▼): the volume changes. **Hang up** ends the call.
*Be called while locked.* Press Back on the home screen: the lock screen comes. Call the device from the parent's phone. The device rings and shows "Incoming call" with **Answer** and **Reject**. Answer, speak, **Hang up**.
*Must happen:* both calls have sound both ways; after Hang up of the second call **the lock screen is back**, not the home screen.

### 4. Texts and the ready-made messages

*Send.* Unlock, tile **Text**: "To whom?". Choose the parent. Without free text the page says "Send one of these:" and lists seven messages, the first "Come pick me up" (D-74), then "I am on my way", "I have arrived", "Please call me", "I will be late", "OK", "Thank you" (D-70). With free text the page is the keyboard, and the right key says **Templates**, which opens the same list. Choose "Come pick me up".
*Must happen:* the notice "Message is out"; the parent's phone receives the text, in the language set for texts (the child's language when none is set).
*Receive.* Press Back on the home screen to lock. From the parent's phone send the device a short text.
*Must happen:* the device vibrates (when message vibration is on); the lock screen says "1 new message". Unlock, tile **Inbox** ("Inbox  (O: Sent)"): the text, under "<time> from <parent>", with **Reply** and **Call back**. Press O: "Sent  (O: Inbox)" shows "Come pick me up", with "arrived" once the network has confirmed it.

### 5. SOS, without alarming anybody

Pressing **SOS** starts the search for the position at once and opens a choice with a countdown. **If nobody chooses, the emergency goes out by itself after 40 seconds, to every contact ticked SOS.** Leaving the page (Back, **Cancel**, the lock) sends nothing.

*5a. The page (always).* Tile **SOS**. The page says "Emergency in 40 s", counting down, with "Emergency! I am here", "Come and get me" and "Cancel". **Press Cancel (or the key 3) at once.**
*Must happen:* the page closes and nothing is sent: the parent's phone receives nothing, and **Inbox**, O, shows no new sent text.

*5b. A real send (optional, only when everybody ticked SOS knows).* Tile **SOS**, choose **Come and get me** (key 2): it is the less alarming of the two texts. Put the device on a window sill.
*Must happen:* the page shows "Locating", then "Position found" (without satellites it goes on after the search time), then "Sent" and "To <parent>". Every contact ticked SOS receives "Alex asks: please pick me up. Coordinates here:" with a map link, the coordinates and "accurate to <n> m", or, without satellites, "No GPS signal after <n> s.". This takes between 25 seconds and about two minutes.

*Not tested live:* the emergency that goes out by itself after 40 seconds, and the five taps in school time (step 9 shows that page and leaves it without a tap).

### 6. The voice recorder (only when it is switched on)

The tile **Recorder** exists only with `[recorder] enabled` (tab **Basics**, "Voice recorder"). Speak into the top of the device: the microphone is there.

*Record.* Tile **Recorder**: the page "Voice recorder" lists "Record a minute" and "Record nonstop". Choose "Record a minute". The page says "Recording" and "Ends in" with the time left; the right key says **+1 min**, and the page "Each press adds a minute". Press it once: the time grows by a minute. Speak for a few seconds and press **Stop** (Back).
*Must happen:* "The recording is saved."; the new recording is at the top of the list, with its date and time.
*Play.* Choose it, then **Play**. The page says "Playing", with the seven boxes of the volume and **Quieter** and **Louder** (or ▲ and ▼), as in a call. You hear yourself, and the volume changes. Back stops.
*Delete.* Choose it, then **Delete**: "Delete this recording?" with the focus on "No, keep it". Choose "Yes, delete": the recording is gone from the list.

### 6b. The books (only when they are switched on)

The tile **Books** exists only with `[reader] enabled` (tab **Basics**, "Book reader"), and needs a book on the card (step 8 adds one).

*Do:* tile **Books**, choose a book. The first page names the keys at the top: "Space: next, Shift: back". Turn a few pages with the space bar and by tapping the lower part of the page, and back with Shift and by tapping the upper third. Leave with **Books**, open the same book again.
*Must happen:* every press turns one page; the bar at the top shows the book's name and how far it is read; the book opens at the place you left.

### 7. Battery and charging

*Do:* tile **Status** without the cable; then plug in the USB cable and look again.
*Must happen:* without the cable "Battery: <n>%" and "Remaining: <h> h <m> min"; with it "Battery: <n>%, charging" (or ", full on cable" when it is full) and "Remaining: unknown". "Battery: unknown" means that the gauge and the voltage disagree: note it. Unplug the cable again.

### 8. The parents' page over Wi-Fi

*Do:* second page, tile **Wi-Fi**, choose **Access point**. The page shows "Network: ...", "Password: ..." and "Page: http://...". Join that network with the parent's phone or a computer (it has no internet; that is right), open the address shown and sign in with the web password.
*Must happen:*
- Tab **Status**: "Firmware" 4.4.1. **Keep Wi-Fi on** starts the ten minutes after which Wi-Fi switches itself off again.
- Tab **Contacts**: the parent's phone has the role **Parent** and **SOS** ticked.
- Tab **Log**: the newest lines, among them the calls and texts of steps 3 and 4.
- The page's **Language** choice switches its words.
- With the books switched on, tab **Books**, **Add books**: choose a `.txt` or `.epub` file. The page counts up and says "<name> is on the phone."; the tile **Books** shows it.

*Prepare step 9.* Tab **School time**, **Add**: tick only today, **From** the present time rounded down to five minutes, **To** fifteen minutes later, tick **Active**, **Save**. The page answers "Saved. Takes effect after restart." Tab **Status**, **Restart**. The device restarts, and the page loses its connection.

### 9. School time

*After the restart* wait until the device has the network again (the time comes from the network; without it there is no school time). Unlock.
*Must happen:*
- The status bar at the top says "School time".
- Tile **Phone**: the notice "School time until <time>", and no list opens. If 112 is entered, the list does open: choose the **parent**, the same notice appears and nothing is dialled. **Do not choose 112.**
- Call the device from the parent's phone: it **does not ring**; the device shows "<parent> is trying to call", and **Inbox** has "Missed call from <parent>".
- Tile **SOS**: "School time until <time>. The device is locked." and "A real emergency? Tap 5 times, each within 10 s of the last." **Do not tap.** Press Back.
- Tile **Recorder** (when it is switched on), "Record a minute": "Not during school time."
- Optional: a text from the parent's phone still arrives and vibrates.

### 10. Remove the test window

*Do:* tile **Wi-Fi**, **Access point**, join and sign in again. Tab **School time**: **Remove** the test window (answer "Remove this entry?" with yes) and **Save** ("Saved. Takes effect after restart."). If the child is not meant to see the **Status** and **Wi-Fi** tiles, switch **Parent tools** off on **Basics** and **Save**. Do not restart from the page: step 11 does it.

### 11. Switch off and on

*Do:* unplug the USB cable. First page, the **power symbol**: the page "Switch off" has one row, **Switch off**. Choose it: the page now asks "Switch off?", with **Cancel** first (the focus starts on it) and **Yes, switch off**. Choose **Yes, switch off**.
*Must happen:* the screen shows the start picture with "Switched off" and keeps it; no key answers. (With the cable plugged in, the row says "unplug USB first" next to **Switch off**, and choosing it does nothing: no question, the device stays on.)
*Then:* switch it on with the switch on the right of the case. Within about a minute "Connected"; unlock: the status bar no longer says "School time", and **Phone** opens "Whom to call?" again.

### 12. The emergency radio (skip it)

The emergency radio is in the firmware since 4.4.0, off by default (`[features] radio`) and not verified on the device. It starts only with an SOS while there is no mobile network, and its check needs a second MeshCore device: it is a trial of its own (open point 9), not a part of this check. Leave the radio off.

## Block B. The log, at the cable (5 minutes)

*Do:* plug the device into the computer and read the whole log. Opening the serial port restarts the device; that is expected. If `python3` says that `serial` is missing, use `~/.platformio/penv/bin/python` in its place.

```bash
python3 scripts/deviceconfig.py read system.log --all > ~/device-check-system.log
grep -n -E "Boot: |Board: expander|Radio: |config: |Cellular: (network|IMS)|Modem sleeps|Recorder: |SOS |Call rejected in quiet hours|WEB: (restart|/config)|SD card: gone|reading a text failed" ~/device-check-system.log
```

The file holds phone numbers and parts of texts: keep it outside the repository and delete it when your notes are done.

*Must be there,* for each start of the check (step 1, the restart of step 8, the start of step 11 and the one the cable just made):

| Line | Meaning |
|---|---|
| `Boot: started after ...` | why the device started (D-76); **never** "after a crash of the firmware" or "after the watchdog" |
| `Board: expander answers, started` | the expander answered at the first try (D-75); "answers at the second try" works but goes into your notes (open point 50); "silent at two tries" is a failure |
| `Radio: asleep, its supply stays on` | the radio chip sleeps and keeps its supply (D-79, open point 51); **never** "Radio: the chip did not go to sleep" |
| `Boot: the runtime runs, firmware 4.4.1` | the version |
| `Cellular: network <name>`, then `Cellular: IMS registered`, then `Modem sleeps` | the network, calls ready, the modem asleep (open point 37) |

*Must be there once each,* from the steps: `Call rejected in quiet hours: <parent>` (step 9); `WEB: /config/settings.toml written (<n> bytes)` twice (steps 8 and 10); `WEB: restart requested` (step 8); with step 6 `Recorder: recording ...`, `Recorder: ... ended after <n> s: saved` and `Recorder: deleted ...`; with step 5b `SOS ping (pickup) started to <parent>` and `SOS ping sent`.

*Must not be there:*
- **no line with `config:`** (issue 113: the settings were read at every start and never overwritten). The one exception is "config: settings.toml was written by the parents' page, a change is kept until the restart and not saved" when the language was changed after step 8; that is intended. Any other `config:` line goes into your notes with its time.
- no `SD card: gone`, no `Recorder: the card refused a write`, no `Recorder: the card stopped answering`, no `samples lost` (open point 51);
- no `Messages: reading a text failed`.

## After the check

Give your notes to the agent; a step that failed becomes an issue with what you saw. The log of Block B also answers these open points in [open-points.md](../open-points.md): 37 (the modem sleeps after the IMS), 49 (the recorder, step 6), 50 (the expander line) and 51 (the radio asleep, the card). The checks that need more than a desk (a start in a tin without network, a discharge to the switch-off, the motion page's loop line) are described there with each point.
