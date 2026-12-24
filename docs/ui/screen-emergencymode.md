# The page of the emergency mode

Code: `src/ui/screens/EmergencyModeScreen.{h,cpp}`; tests in `test/test_screen_emergency_mode/`. What the mode does is [core/emergency-mode.md](../core/emergency-mode.md) (D-96). The page is reached by the last tile of the second page of the home screen, on every device ([screen-home.md](screen-home.md)).

## While the mode is off

The page says what the mode does and shows a word: "emergency", "notfallmodus", "urgence", "nouze", "katastrofa" (`emergency-mode.word`; letters from a to z only, so that every keyboard layer has them; a catalog on the card whose word is anything else, or longer than 16 letters, gets "emergency"). Whoever types it into the field sees the key "Switch on". Upper and lower case are the same; other characters are not taken. Back deletes the last letter and goes back from an empty field. What was typed is gone when the page is opened again.

The word, the field and the line above them stand at the foot of the page and are whole in every language; the explanation has the room above.

## While it is on

| Row | Value | Enter or a tap |
|---|---|---|
| Radio | on, off, "does not start" | starts or stops the radio, without a restart. Writing is on the radio page, whose tile is on the first page now. While the radio of an SOS runs the row leads to the SOS page, whose "End SOS" ends it |
| Mobile network | off, "searching ...", connected | switches the modem off, or on, which looks for a network at once |
| Search every 30 min | on, off | the automatic search |
| GPS | on, off | the receiver all the time, or only when something needs it |
| End emergency mode | "press twice", "press again: off" | the second press on the row ends it and goes back; moving the focus or leaving the page takes the first press back |

The page can be opened again at any time. Back leaves the mode as it is.

## Tests

`test_screen_emergency_mode`: the words of the page, only the whole word counts, capitals and other keys, the word typed in every language, deleting and going back, afresh on entering, every row, a radio that does not start, the two presses, opened again, taps, the layout in every language and the pseudo-language, pictures in English and German (`emergency_mode_off_*`, `_typed_*`, `_on_*`).
