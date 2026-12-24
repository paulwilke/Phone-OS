# Release 4.4

Version 4.4.0 of Phone OS: the book reader, books over the parents' page, and a parents' page that stays reachable in the home network. What changed is in [../CHANGELOG.md](../CHANGELOG.md). Everything about 4.3 that this page does not change ([release-4.3.md](release-4.3.md)) stays, 4.3.4 included.

**4.4.1** corrects four faults of 4.4.0 and changes nothing else: an answer goes to who wrote the message on show, an SOS always finds a place among the waiting texts, 112 can be called in school time when the parents have entered it as a contact, and the modem no longer stays dead when it is switched off while it starts ([decisions.md](decisions.md) D-98). It is host-tested and compiled, not verified on the device. Leave the emergency radio off: the known faults with it on are in the changelog.

## What changes for the parents

- **A book reader the parents can switch on** (D-83). On the parents' page, Basics, **Book reader**: off by default. Switched on, the child has a tile **Books** after the restart.
- **Books are added on the parents' page** (D-84), tab **Books**: `.txt` and `.epub` files without copy protection, several at once. They can also be copied into the folder `books` on the card with a computer ([apps/reader.md](apps/reader.md)).
- **The page stays reachable in the home network** (D-86 to D-88), and the phone joins the strongest access point. It does not change the access point while it is connected; switching Wi-Fi off and on chooses again. While Wi-Fi is on the phone uses more current than before (estimated 50 to 80 mA); it still switches itself off after the idle time.
- **An update needs nothing on the card changed.** The folder `books` is made when the first book is added.

## What changes for the child

- **Books** (when switched on): a shelf by title, three text sizes, the place kept in every book. Tap the lower part of the page or press the space bar for the next page, tap the upper third or press Shift for the one before ([ui/screen-reader.md](ui/screen-reader.md)). Not during school time.
- **The touchscreen comes back on its own** when its chip was not found at the start (D-85).
- **Choosing a language** goes back to the options at once (D-81).

## What was checked, and where

| Kind | What | Where |
|---|---|---|
| Tested on the host | the archive, EPUB and text reading with damaged and crafted files, the line breaking, the shelf, the places, the pages and keys; the upload in pieces with a card that refuses and a power cut; the Wi-Fi log lines, the memory watch; the touch retry; the page's retries. The same tests run under the address and undefined-behaviour sanitizers | `pio test -e native`, `pio test -e native-asan`, `test/test_web_page` |
| Run in the simulator | the reader, the shelf, the emergency radio on a fake radio | `pio run -e sim` |
| Compiled | the firmware | `pio run -e device` |
| Tried on the device on 2026-12-22, with test builds of this version | by the owner: the shelf, reading, turning pages by tap and key, the sizes; adding six books (one of 3.4 MB, one name with an umlaut), replacing and deleting; the page in the home network after D-87 and D-88 (no stalled answer; the largest free block of the memory the radio sends from was 229 KB, 1.5 KB when the page stalled before); calls both ways, texts both ways, cancelling the SOS, a recording made, played and deleted, choosing a language | [decisions.md](decisions.md) D-83, D-84, D-86 to D-88 |
| Not seen on the device | the emergency radio (open point 9); the touch chip found later (open point 53); Shift doing nothing outside a book (host-tested, changed after the last test build) | [open-points.md](open-points.md) |

## What the owner tries on the device

The device check ([testing/device-check.md](testing/device-check.md), in German [de/geraetecheck.md](de/geraetecheck.md)), which now has a step for the books. What it does not cover of the reader is in open point 52.
