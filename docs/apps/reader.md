# The book reader

Decision D-83. The second app built into the firmware ([recorder.md](recorder.md) says how an app is built in). It reads books from the card: plain text files and EPUBs, set in lines and pages for the e-paper so that they read well. The page is [../ui/screen-reader.md](../ui/screen-reader.md).

Model and credit: InkDeck by hasmeni (MIT, <https://github.com/hasmeni/inkdeck>), an e-book reader for the same T-Deck Pro, showed what a reader on this device needs; its EPUB code comes from Draftling by clackups (MIT). Neither could be taken as a library: both read the card and draw directly, which an app here must not ([recorder.md](recorder.md), the layer check). The XML scanner of `src/apps/reader/Xml.cpp` is adapted from Draftling's `epub.cpp`, with its notice; the rest is written here, so that every part is tested on the host. [../../THIRD_PARTY.md](../../THIRD_PARTY.md) lists both.

## Settings and the card

| Key | Default | What it does |
|---|---|---|
| `[reader] enabled` | `false` | the tile **Books** on the child's page |

The books are `.txt` and `.epub` files directly in `/books/` on the card, put there with a computer or sent from the parents' page (tab **Books**, D-84, [../web/web-interface.md](../web/web-interface.md)). A file may have the name it had there: blanks and letters of any language ("Grimms M&auml;rchen.epub"), up to 120 bytes, still never a path. This is the one folder with such names: the card's path check (`safepath`, `src/app/SafePath.cpp`) allows them for files directly in `/books/` and keeps the narrow rule (letters, digits, `. _ -`) everywhere else. The shelf shows a book by its title: an EPUB's `dc:title`, a text file's first line when it is short (at most 60 bytes), else the file's name without its ending, `_` as a blank. A name a Mac wrote with separate accents is shown composed. At most 300 books are listed.

`/books/reader.pos` is the reader's own file: the text size, and for each book the place (chapter and byte offset), how far it was read, when it was read last, and its title. A book whose size changed is another book and starts at the beginning. A damaged file is ignored.

**Build switch.** `-D PHONE_OS_APP_READER=0` leaves the reader out (`src/apps/Apps.h`). It costs about 225 KB of flash: 171 KB of hyphenation patterns, 36 KB of code and 15 KB for the two reading fonts (measured in the symbols of the firmware, 2026-12-21; with the MeshCore radio of main the whole firmware is 2.09 MB of the 3.3 MB slot).

**The crash lock.** As for the recorder: a start after a crash or the watchdog with the reader's page open switches `[reader] enabled` off and logs "Reader: switched off, its page was open when the firmware failed; the parents switch it on again". A book that makes the reader fail must not do it at every start.

## Reading

**Formats.** EPUB 2 and 3: the container, the package (`dc:title`, `dc:language`, the manifest, the spine without `linear="no"` items) and the chapter titles from the navigation document or the NCX. ZIP with the methods stored and deflate (an inflater of its own, `Inflate.cpp`); ZIP64 and encrypted entries are refused. An EPUB with copy protection (a file META-INF/rights.xml, or an encryption.xml that encrypts more than fonts) is refused with its own message. A chapter may have 4 MB of XHTML. Text files in UTF-8 or, when they are not valid UTF-8, Windows-1252 (which covers Latin-1); Windows and Mac line ends. A text file is read in parts of 32 KB cut at a paragraph, so a book of any size opens at once and needs little memory.

**What becomes of the text.** Paragraphs, headings (`h1` to `h6`), line breaks (`br`), rules (`hr`, a blank line), lists (each item with "– "), preformatted text with its lines; scripts, styles, pictures and the head are left out. Characters the fonts do not have are replaced by look-alikes they do have (a non-breaking hyphen by "-", a bullet by "·"); invisible characters are dropped. A text file keeps its lines, unless it is prose broken at a fixed width (most lines 50 to 82 bytes long, with blank lines between paragraphs): then a line end is a blank and a blank line ends a paragraph.

**Typesetting** (`Layout.cpp`).
- Lines are justified: the room left is shared out over the spaces, pixel by pixel. A space may grow to three times its width; a line that would need more stays flush left, and so does the last line of a paragraph.
- A word that does not fit is broken where the book allows it: at a soft hyphen (the author's, which then are the only places), after a hyphen it already has ("Hans-|Peter"), or at a hyphenation point of its language (Liang's patterns for German, Czech and Slovak, [hyphenation.md](hyphenation.md)), with a hyphen drawn at the end. A break is made only where the line would otherwise be loose, and never on more than two lines in a row; a word longer than a line is broken as often as it must.
- The language is the EPUB's `dc:language`; a text file is taken to be in the language of the interface. A language without patterns breaks only at hyphens.
- A paragraph with line breaks is verse (a poem, a song, an address): flush left, not hyphenated, and a verse too long for the line goes on in a line indented by an em, so that each verse still starts at the edge.
- Headings are centred in the bold `Tile` font, with a line of room above and half a line below, and never alone at the foot of a page. Paragraphs are half a line apart.
- Three text sizes: 12, 14 and 18 pixel Helvetica (`BookSmall`, `Text`, `BookLarge`); 14 is the default. A change keeps the place.

**The place.** A page is found again by the byte offset of its first line, so the place survives a change of size. It is saved when the page is left (a call, the lock, the home key), when the book is closed and at least every minute while reading: an empty battery costs at most a minute. Opening the page again opens the book that was open, at the same page. The footer says how far the book is read, by the share of the chapters' sizes.

**The phone's rules.** School time closes the book that is read and refuses to open one; the shelf says "Not during school time." An open book keeps the device unlocked for up to ten minutes after the last key or tap, because a page is read for longer than the device's two minutes; then it locks as always, and unlocking shows the home screen. A call takes the screen as everywhere.

**What it does not do.** No pictures, tables as text only, no fonts or styles of the book, no footnote links, no search, no bookmarks other than the place. Books come onto the card with a computer or over the parents' page (D-84): as they are, the same file either way.

## Code

`src/apps/reader/`: `Inflate`, `Zip` (the archive), `Xml` (the scanner, from Draftling), `Epub` (the package), `Flow` (XHTML and text into paragraphs), `Hyphenator` and `hyphenation/` ([hyphenation.md](hyphenation.md)), `Layout` (lines and pages), `Book` (EPUB and text files behind one interface), `Shelf` (the folder and `reader.pos`), `Reader` (the open book, the rules), `ReaderView` (the page). The reader allocates a chapter's text and its lines; blocks over 4 KB go to PSRAM.

## Tests

`test_reader_archive` (inflate with stored, fixed and dynamic blocks, damaged and cut streams, every single-bit flip; ZIP directories, ZIP64, encryption, methods, limits; EPUB titles, languages, chapters, nav and NCX titles, copy protection, what is not an EPUB), `test_reader_text` (XHTML and text files into the flow, Windows-1252, joined prose and kept verse), `test_reader_layout` (justification and its limit, hyphens never three in a row, soft hyphens first, existing hyphens, verse, headings at a page foot, pages found again after a size change), `test_reader` (the folder's names, the shelf and its file, text files in parts that lose nothing, turning through chapters, the place kept, the minute's save, school time, books that cannot be read), `test_screen_reader` (the page), `test_hyphenation`, `test_safe_path` (the books folder's names), `test_app_switch`, `test_screen_home` (the tile), the scenario `sim/scripts/book-reader.txt` on the card `sim/data-reader` (public-domain books, sources in `sim/data-reader/SOURCES.md`). Not host-tested: the crash lock's marker and the speed on the device.
