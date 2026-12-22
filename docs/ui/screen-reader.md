# The book reader's page

Code: `src/apps/reader/ReaderView.{h,cpp}` in the frame `src/ui/screens/AppHostScreen.h`; tests in `test/test_screen_reader/`. The page behind the tile **Books** on the child's page of the home screen ([screen-home.md](screen-home.md)), there only when the build has the reader and the parents switched it on (D-83). What the reader does underneath is [../apps/reader.md](../apps/reader.md).

## The views

| View | Shows | Keys |
|---|---|---|
| the shelf | the title **Books**, a line when a book could not be opened or school time runs, then the books by title, the one read last first, each with how far it is read ("Max und Moritz  7 %"); without books "No books yet. Parents add them on the parents' page or copy .txt and .epub files into the folder books on the card." | Select or a tap on a row: opens the book where it was left; Back leaves the page |
| a book's page | the page of text in the column; under a rule the chapter's title (or the book's) on the left and how far the book is read on the right, "The end" on the last page; over the foot of the page, until the next turn, why the last turn went past a part ("A part of this book could not be read and is left out.") or did not turn (the card did not answer); "Opening the book ..." while a part far into a long chapter is reached | Down, the space bar or a tap on the right two thirds: the next page; Up or a tap on the left third: the page before; both go on into the next or previous chapter; **Options** (Select); **Books** (Back): closes the book |
| the options | **Options**: **Larger text**, **Smaller text**, and **Contents** for a book with chapter titles | Select: a larger or smaller text (back on the page, at the same place), or the contents; Back: to the page |
| the contents | **Contents**: the chapters by their titles | Select: that chapter's first page; Back: to the page |

A soft-key tap and the Enter key arrive alike, so the action key of a book's page opens the options and a page is turned by Down, the space bar or a tap. An open book keeps the device unlocked for ten minutes after the last key or tap.

## Tests

`test_screen_reader`: the shelf by titles; the empty shelf's words; a book's page with its footer and keys, turned by key, by the space bar and by taps, Back to the shelf and from there off the page; the options with a larger text and the contents; a text file without the contents; a book that cannot be read, said on the shelf; a part left out and the wait for a far part, said on the book's page, the place reached after a size change meanwhile; school time closing the book; the device kept unlocked for ten minutes after the last key; every view inside the screen in every language. The scenario `sim/scripts/book-reader.txt` goes through the same in the simulator.
