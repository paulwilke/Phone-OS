# The radio page

Code: `src/ui/screens/RadioScreen.{h,cpp}`; tests in `test/test_screen_radio/`. The long-range radio that carries messages where the mobile network does not reach. The page says "radio" everywhere and never the name of the software underneath.

A head line says in one sentence how it is: not allowed, off, nobody in range, ready (with the strength in dBm when it is known). Under it the controls the state offers, as buttons, and when the radio runs the contacts it knows:

| State | Controls |
|---|---|
| not allowed by the profile | none; the page says so |
| off | "Switch radio on": asks the application to start it and attach it (`requestRadioStart`) |
| running | "Radio off" (`switchRadioOff`: the host stops the radio, without a restart, so that a text waiting for the network stays in the queue, D-94). Not during the SOS's radio emergency, which "End SOS" ends (D-62) |
| running, and nobody has told the time for three minutes since the start | also "Set date and time" above the contacts, which opens [the page that sets the clock](screen-setclock.md) (D-92). The row comes and goes by itself and leaves a selected contact selected |

While the [emergency mode](../core/emergency-mode.md) is on the page works whether or not the profile allows the radio.

There is no save mode on this page: it is the battery saving of the radio's emergency and nobody switches it ([emergency-radio.md](../core/emergency-radio.md)).

**The foot of the page** says where the radio setting holds: "The radio setting holds for Europe only (EU, 869 MHz)." (`radio.europe`, in every shipped language; D-61). It is drawn under the list where the profile allows the radio, and the list gives up the room for it. The words say Europe and not the name of the software. Under it, a second note, "Ideally a LoRa antenna is screwed on for the radio." (`radio.antenna`), in the same languages.

**The control "Check mobile network now"** (`radio.search`) is offered during the radio's emergency (D-67) and while the emergency mode is on (D-96) only: it asks for one search of the mobile network (`AppCore::searchMobileNetwork()`: the modem is switched on for at most 90 seconds and stays on if it finds a network, [connectivity.md](../core/connectivity.md)). Otherwise it is not offered.

A contact is a row with its name (shortened with "..." like every name) and under it its way (direct, or via detours) and when it was last heard ("3 min ago"; "heard" when the radio gave no time or the device has none). **Enter on a contact writes to it** over the radio: it is left in the session (`Session::recipient`, `viaRadio`) and the compose page opens. This holds for every contact the radio hears, whatever the free-text switch says (D-90); without that switch the compose page offers the short texts. Back from writing, that contact is selected and not "Radio off" (D-94).

Buttons and sub-lines wrap inside their rows, so a row is as high as its words need; the list scrolls with the focus (one row at a time, stopping at both ends) and shows a scroll bar when it is longer than the page.

**Layout.** Every state, the radio's emergency with its control too, is drawn inside the screen in every shipped language and the pseudo-language (40 % longer than any real one); only the one action word beside the arrows may reach into the soft-key bar in the pseudo-language.

## Tests

`test_screen_radio`: not allowed; off and the start request; running with nobody; ready with strength, way and age; no strength and detours without a time; German words; no save-mode button; the note on Europe and the one on the antenna in the five languages; the control that checks the mobile network, offered during the emergency only, in English, German, Czech and Slovak; writing to a contact with and without free text; the row that sets the clock; the radio off without a restart, and not during the emergency; the contact selected after writing; a long name; twelve contacts scrolling to the last; the first row; touch; back and the arrows; layout in every language in five states; pictures in English and German.
