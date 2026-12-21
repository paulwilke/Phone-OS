# Proposal: a book reader for Phone OS

**A proposal, nothing here is decided.** Written on 2026-12-21 from Phone OS `main` at `a839d3d` (4.3.3) and Inkdeck 0.1.2 (`677236d`). The owner asked whether to take over the reader of "the other project" or to build one of our own. The other project is [Inkdeck](https://github.com/hasmeni/inkdeck), the variant of Phone OS with a reader, a writer, an agenda and voice memos built in; no reader exists in the owner's neighbouring projects (`tintenphone`, `tintenuhr`, `privacy phone`). Nothing here was built, flashed or measured on the device.

## Recommendation in short

Build the reader as our own app in the shape of D-77 (`src/apps/reader/`, like the recorder), and take one part over: the EPUB code that Inkdeck uses, which comes from [Draftling](https://github.com/clackups/draftling) and is under the MIT licence like this repository. Inkdeck's reader is the model for the behaviour (keys, the place in each book, the text size), not for the code: its screen was written before D-77 and reaches into the phone's core.

Three pull requests, each usable on its own:

1. **Text books.** The bookshelf in `/books`, `.txt` files, pages, the place in each book, two or three text sizes, the typographic punctuation in the font. The child can read from this one on.
2. **EPUB.** Draftling's converter behind the app's folder, chapter by chapter, with host tests and a measurement on the device.
3. **Hyphenation** for German, Czech and Slovak, only if the owner wants it (open question 3).

## What the child gets

- A tile **Books** on the child's page, there only when the build has the reader and the parents switched it on (off by default, as with the recorder).
- The books in `/books` on the card, listed by title; the one read last is on top. Enter or a tap opens a book where it was left.
- Next page: the microphone key (as in Inkdeck), Enter, Space or a tap on the right half. Previous page: `$` or a tap on the left half. Back: the bookshelf.
- A thin line at the top with the title and how far the book is read ("37 %"), not chapter and page numbers.
- The text size, two or three steps, kept for all books.
- The place in every book is kept on the card and survives a restart, a call and an empty battery.
- A call, school time (if the owner decides so) and the lock take the page away like every other app page; coming back opens the same page of the same book.

Left out on purpose: bookmarks, notes, search, a dictionary, pictures, PDF, books in shop formats (Kindle), any download from the internet. Each of them costs more than a child gains from it on a screen of 240 × 320 pixels.

## The device as a reader

| Fact | Consequence for the reader |
|---|---|
| Screen 240 × 320 pixels, 1 bit, GDEQ031T10 | portrait only. The page area inside the app frame (status bar 22 px, soft keys 32 px) is about 240 × 264 px |
| The text font `helvR14` (20 px, line height about 23 px) | about 11 lines of about 30 characters, roughly 330 characters a page. With a 12-point face of the same family (`helvR12`, same licence, same source) about 13 lines of 35 characters, roughly 450 |
| Partial refresh about half a second, a full refresh every tenth change (`ui/RefreshPolicy`) | page turns are partial; ghosts are cleared every tenth page, as everywhere on the device |
| The font draws Latin-1, the 23 Czech and Slovak letters of D-60, Œ œ Ÿ € | books also need `‚ ‘ ’ „ “ ” – — … ‹ ›` and the soft hyphen. All of them are in the Adobe Helvetica sources already stored here; they only have to be added to `assets/fonts/charset.txt` (a few hundred bytes per font) |
| 16 MB flash, application slot 3.2 MB, firmware about 1.70 MB (built on 2026-12-20) | about 1.6 MB free in the slot. A reader of 90 to 350 KB fits |
| 8 MB PSRAM | a whole chapter (even an unusually large one of 1 MB) fits; nothing has to be streamed for memory's sake |
| The main loop is single-threaded and watched for 30 s (D-76) | the reader must not hold the loop for long: a call that rings must still be answered. A chapter is unpacked in one step only if that step stays well below a second; otherwise in slices from `poll()`, as the recorder moves its samples |
| `inflate` (tinfl of miniz) is in the ESP32-S3's ROM | unpacking EPUB costs no flash on the device; the host tests need a copy of miniz (MIT) |
| `apps::Folder` accepts plain ASCII names of at most 40 characters | a book whose file name has an umlaut or a space is not listed. See open question 4 |
| The parents' page takes request bodies of at most 8 KB | books cannot be uploaded through the parents' page today; they go onto the card with a card reader. See open question 5 |

## Candidates to take over

### Inkdeck's reader (with Draftling's EPUB code)

[Inkdeck](https://github.com/hasmeni/inkdeck) by hasmeni, 0.1.2 of 2026-12-14, a variant of Phone OS 4.2.

| | |
|---|---|
| Licence | MIT for Inkdeck's own code (its `LICENSE` keeps the Phone OS notice); the EPUB code is Draftling's, MIT, "Copyright (c) 2025 clackups". **Compatible** with this repository: MIT into MIT, the notice goes into `THIRD_PARTY.md` and travels with the file. Inkdeck's PDF preview (PDF.js, Apache-2.0) belongs to its web page, not to the reader, and is not needed |
| Formats | EPUB, TXT, Markdown. PDF is not read on the device |
| Size | in Inkdeck's tree: [the EPUB code](https://github.com/hasmeni/inkdeck/tree/677236da843ecba124f8e0169e9efb37e1afd8a9/lib/draftling_epub) 1165 lines, the bookshelf (`Library` in its `src/app/`) 307, the screen (`ReaderScreen`) 660, the device's adapter (`Esp32EpubReader`) 72: about 2200 lines. Flash not measured separately; the whole of Inkdeck is about 0.8 MB larger than Phone OS, most of it the writer, the agenda and PDF.js |
| Memory | the compressed and the unpacked chapter in PSRAM (up to 8 MB a chapter), the converted chapter in a buffer of 1 MB in PSRAM. Fine on this board |
| EPUB approach | reads the ZIP's central directory, then the container, the package (OPF), the spine and the table of contents; unpacks one chapter whole with the ROM's tinfl; turns its XHTML into Markdown (headings, emphasis, lists, quotes, rules; pictures as "[image]"). Characters the font lacks become ASCII look-alikes. The soft hyphen is dropped |
| Hyphenation | none; lines break at spaces, a word wider than a line is cut |
| Drawing | the device's own text engine and refresh policy (it is Phone OS underneath); a page turn is a partial refresh |
| Fit with D-77 | **poor as it is, good after a rework.** The reader is a `ui::AppScreen`, so it has `AppCore` and could dial; it changes five shared files (`ScreenIds.h`, `HomeScreen`, `AppCore.h`, `Runtime`, `device/main.cpp`); `Library` lives in `src/app/` and reads `/books` through `ConfigStore` directly; the EPUB code opens files with `fopen("/sd/...")` beside the card's own layer and is reached through a capability in `device/`, so none of it runs on the host. It has no host tests. Some reasons are English sentences, which our catalogs would have to replace |
| Verdict | **take over the EPUB converter, not the reader.** The converter is plain C++ over a few calls (open, read at an offset, inflate) and can be made to read through `apps::Folder` and run on the host; the screen and the bookshelf are quicker to write again in the recorder's pattern than to untangle |

### Other readers for the ESP32 and e-paper

Seen through the projects' repositories on 2026-12-21; nothing was built or run. Licences are the repositories' own statements; the two marked "checked" were read in the files themselves.

| Project | Licence | Formats, approach | Hyphenation, letters | Fit for us |
|---|---|---|---|---|
| [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader), open firmware of the Xteink X4 and other ESP32 readers; v2.1.0 of 2026-12-15, very active | MIT for its own code (checked: the `LICENSE` says so, and that the combined binary is GPL-3.0 because it links wolfSSL); third-party parts keep their own (expat, miniz, uzlib, fonts under OFL, some patterns under LPPL) | EPUB 2 and 3, TXT, its own XTC; streams ZIP entries, parses XHTML with expat, caches each chapter's layout on the card | Liang patterns compiled into tries (from Typst's `hypher`), read from flash; de, not cs or sk. Fonts converted from TTF, Latin Extended-A covered | **a source of parts, not a base.** Built on Arduino 3 and ESP-IDF 5 (we are on 4.4), its own display and font layers, binaries of 5 to 6 MB. Its hyphenation code (`LiangHyphenation`, one file) and the trie format are the parts worth borrowing for step 3 |
| [Meck](https://github.com/pelgraine/Meck), a MeshCore firmware for this very board | MIT per GitHub; its display driver files derive from GxEPD2 (GPL-3.0) | TXT and EPUB, an EPUB converted to plain text on the card at first opening (ROM inflate, container, OPF, spine, tags stripped) | none; a 6 × 8 font in code page 437, so č ř ž ě ů ľ ĺ ŕ are missing | **nothing to take.** The reader is simpler than Draftling's converter, and its panel driver is the GPL code `THIRD_PARTY.md` keeps out. Meck is already the source of our pin map (facts only) |
| [EPub-InkPlate](https://github.com/turgu1/EPub-InkPlate), v3.0.1 of 2026-08-25 | MIT, but the Inkplate drivers it needs are GPL-3.0 | EPUB with CSS, FreeType, PugiXML, ESP-IDF 5.5 | Liang tries for 16 languages including de, cs and sk | **a reference only.** Proves that full layout with hyphenation runs on an ESP32 with PSRAM; too large and too far from our layers to take over |
| [diy-esp32-epub-reader](https://github.com/atomic14/diy-esp32-epub-reader) by atomic14, last change 2022-11 | MIT | EPUB through miniz and tinyxml2, whole chapter in memory | none; fonts cover Latin-1 and Latin Extended-A | **outdated.** Readable, but CrossPoint grew out of it and is better |
| [Draftling](https://github.com/clackups/draftling) by clackups, the source of Inkdeck's converter, active | MIT | EPUB to Markdown, one chapter whole with the ROM's inflate; pictures dithered | none | **the part to take** (above) |
| LilyGO's [T-Deck-Pro](https://github.com/Xinyuan-LilyGO/T-Deck-Pro) and [T-Deck-MAX](https://github.com/Xinyuan-LilyGO/T-Deck-MAX) | GPL-3.0 and MIT | no reader in the source; the factory firmware list is said to have a "reader program", apparently as a binary only (not verified) | | **nothing to take** |

Not used on purpose: [Papyrix](https://github.com/bigbag/papyrix-reader), a CrossPoint fork under a licence of its own that is not an open-source licence; readers under GPL-3.0 or AGPL-3.0 (M5Paper-ePub-reader, FlickBook, and Book32, a different project that is also called "InkDeck"), because their code would make our firmware GPL (decision D-27 chose MIT, and GxEPD2 was refused for this reason).

### Hyphenation patterns

The patterns for all three languages exist under the MIT licence, compiled into tries by [hypher](https://github.com/typst/hypher) (code MIT or Apache-2.0); the licence lines below were read in hypher's copies of the pattern files.

| Language | Patterns | Licence | Trie |
|---|---|---|---|
| German | `hyph-de-1996` (reformed spelling) | MIT | 206 KB |
| Czech | `hyph-cs-sojka` (2019) | MIT | 41 KB |
| Slovak | `hyph-sk` (Chlebíková, 1992) | MIT | 13 KB |

The Czech patterns of the TeX distribution (`hyph-cs`, 1995) are GPL and are not needed.

## Our own reader

### Scope

The scope of "What the child gets" above, built as an app of D-77:

| Part | Where | What it does |
|---|---|---|
| `Shelf` | `src/apps/reader/Shelf.{h,cpp}` | the books in the folder, their titles, the order (last read first), the place in each book and the text size in one small file `reader.pos` in the same folder, written through the card's safe write |
| `TextSource` | `src/apps/reader/TextSource.{h,cpp}` | a `.txt` book as UTF-8 text. A file that is not valid UTF-8 is read as Windows-1252, which is what older German text files are; a byte order mark is skipped |
| `EpubSource` | `src/apps/reader/Epub.{h,cpp}` | Draftling's converter, changed to read through `apps::Folder::read` at an offset instead of `fopen`, and to give plain paragraphs with three marks (heading, emphasis, paragraph start) instead of Markdown. Pictures, tables and styles are dropped; the reasons are codes, the words are in the catalogs |
| `Paginator` | `src/apps/reader/Paginator.{h,cpp}` | lays a chapter into pages for a font and a page size with `ui::text::width`; breaks at spaces, at soft hyphens and, with open question 3, at the hyphenation points. A page is a byte offset, so the place in a book survives a change of the text size |
| `ReaderView` | `src/apps/reader/ReaderView.{h,cpp}` | the bookshelf and the page as an `apps::View`; keys, taps, the line at the top |
| fonts | `assets/fonts/charset.txt`, perhaps a `helvR12` face | the punctuation of books; a second reading size from the same Adobe family |
| switch | `src/apps/Apps.h`, `config/schema.toml` | `-D PHONE_OS_APP_READER=0` leaves it out of the build; `[reader] enabled = false` until the parents switch it on |

The layer check stays as it is: everything of the reader is in `src/apps/` and includes only `apps/`, `hal/`, `i18n/` and `ui/`.

### Correct text in German, Czech and Slovak

- **UTF-8 throughout.** The text engine already decodes UTF-8 and draws a replacement glyph for anything it lacks, so a missing character is visible rather than silent.
- **The letters.** German and Slovak are complete in the font today; Czech lacks only the capital Ů, which D-60 left out because its ring is taller than the font's ascent. A reader with a larger line height could draw it; otherwise it falls back to U.
- **Punctuation.** German books use `„ “ ‚ ‘ – …`, Czech and Slovak the same quotation marks. Adding the eleven characters listed above to the charset makes books look right; without them the converter writes `"` and `-`, as Inkdeck does.
- **Hyphenation.** Without it, lines break at spaces only. On a line of 30 characters a German compound ("Geburtstagsgeschenk" has 19 letters) leaves a visibly ragged right edge, but the text is complete and correct, and the soft hyphens some EPUBs carry already give good breaks. With it, the reader uses Liang's patterns (the method of TeX and of most e-readers): CrossPoint's matcher for hypher's tries (MIT, one file) or one of our own of about 150 lines, and a trie per language. The tries are the cost, see open question 3.

### Size (estimates, not measured)

| Part | Code lines | Test lines | Flash |
|---|---|---|---|
| Shelf, text source, paginator, view (PR 1) | about 900 | about 600 | about 30 KB, plus 0.5 KB of punctuation glyphs; with `helvR12` about 35 KB more |
| EPUB (PR 2) | about 1100, most of it Draftling's | about 400, with small EPUB files made by the test | about 25 KB; inflate is in the ROM |
| Hyphenation (PR 3) | about 200 | about 200 | about 10 KB of code plus the patterns: 206 KB for German, 41 KB for Czech, 13 KB for Slovak (260 KB for all three); or the tries as files on the card, at no flash |

Together about 90 KB without hyphenation, about 350 KB with the patterns of all three languages in flash, of the 1.6 MB free in the application slot. For comparison, the recorder is 904 lines and about 34 KB.

Time: each of the three pull requests is a piece of the size of the recorder. The first can be read on the device as soon as the owner flashes it; the EPUB step needs one session at the device to measure how long the largest chapter of a real book holds the loop.

## Comparison

| | Port Inkdeck's reader as it is | Own app, Draftling's EPUB code (recommended) | Own app, own EPUB code |
|---|---|---|---|
| First readable version | fastest for EPUB: the code runs today, on Inkdeck | text books first, EPUB in the second step | as the middle column, EPUB later |
| Keeps D-77 (no `AppCore` in an app, the layer check) | no: the screen needs `AppCore` and edits five shared files; the layer check would need an exception | yes | yes |
| Host tests | none to take over; the EPUB code cannot run on the host as it is | all of it on the host, EPUB with miniz | all of it on the host |
| Licence | MIT, notices of Draftling and Inkdeck | MIT, notice of Draftling | nothing third-party except miniz in the tests |
| Shared work with Inkdeck later | the same code, but in a shape we would not keep | the converter is the same file; Inkdeck could take our app later | none |
| Risk | a reader that can dial; English error texts; a chapter in one blocking step, untested | the converter's blocking time has to be measured | the most work; EPUB's corner cases found again |

## Open questions for the owner

1. **Which way?**
   - *Own app with Draftling's EPUB code (recommended):* fits D-77 and the tests, text books in the first step, EPUB in the second. About three pieces the size of the recorder.
   - *Inkdeck's reader as it is:* EPUB sooner, but an app with the core's rights, five shared files changed, no tests, and a rework later anyway.
   - *Everything our own:* the cleanest, the slowest; no gain the second way does not already give.
2. **Text books first, or wait for EPUB?** Text books first means the son reads within the first step, but only `.txt` files (Project Gutenberg and similar have most classics as text; children's books from a shop are EPUB). Waiting means one larger pull request and a later start.
3. **Hyphenation?**
   - *No:* ragged right edge, nothing to license, no flash for patterns. Soft hyphens in a book are still used.
   - *Yes:* fewer half-empty lines on a narrow screen. Costs a third pull request and 260 KB of flash for the three languages (or only German, 206 KB; or the patterns as files on the card). The patterns are MIT, so nothing changes for the licence.
4. **Book names with umlauts or spaces.** `apps::Folder` lists only plain ASCII names (a path check, so the owner's decision per CONTRIBUTING rule 7).
   - *Keep the check:* the parents name files `raeuber-hotzenplotz.epub`; the bookshelf shows the title from inside the book anyway, so the child sees the real title. A file with another name is not shown, and the page should say how many were left out.
   - *Widen it for the reader's folder* to UTF-8 names without `/`, `\` and control characters: any file copied from a computer appears, at the price of a looser check in the one class every app uses.
5. **How do the books get onto the card?**
   - *Card reader:* nothing to build; the card has to come out of the device.
   - *Upload on the parents' page in pieces:* the page has a download in pieces since D-77; an upload in pieces of 8 KB would be its own pull request and its own decision, because it writes files of any size to the card over Wi-Fi behind the parents' password.
6. **When may the child read?** During school time the recorder refuses to start. For the reader:
   - *Refused during school time,* as the recorder (the simplest rule, the same for every app);
   - *allowed during school time* (reading is rarely the problem in class, but the device stays in the hand).
   Either way a call takes the page away and the lock ends it.
7. **Talk to Inkdeck's author?** The earlier draft "optional modules" (14.12.2026) proposed sharing one reader with Inkdeck. With D-77 the shape is ours; Inkdeck could take the reader back later. Asking costs nothing now, but makes us wait for nobody: the plan above does not depend on the answer.
8. **Books with DRM.** Most children's books bought in German shops are EPUBs with a watermark (readable) or with Adobe's copy protection (not readable by any open reader, and removing it is not allowed). Kindle books are a format of their own. The reader will say "This book is protected and cannot be opened" rather than show nothing. Nothing to decide unless the owner wants such books, which this device cannot do.

## What this proposal does not cover

Pictures in books, PDF, comics, reading aloud, buying or downloading books, syncing with another reader. None of it is planned.
