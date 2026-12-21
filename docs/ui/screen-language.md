# The language page

Code: `src/ui/screens/LanguageScreen.{h,cpp}`; tests in `test/test_screen_language/`. Every language the translator has, by the name it calls itself ("Deutsch", "Français"), so that a child who cannot read the present language finds theirs. The languages parents put on the card (`/lang/<code>.toml`) are listed like the built-in ones; a name that is too long is shortened with "..." inside its row.

**Choosing applies at once and goes back.** The page calls `AppCore::setInterfaceLanguage(code)` and nothing else: it does not switch the translator itself (a test gives the page a translator of its own and shows that only the core's changed). The next frame is in the new language. The core keeps the code in the profile (`Profile::interfaceLanguage`) and applies it again at start; the runtime writes it to `settings.toml` on the card ([runtime.md](../core/runtime.md); the scenario `language-page` checks the file). The language of the SMS is the parents' and does not change.

When the core takes the choice, the page goes back one step (`Navigation::back`), to the page that opened it (the options), which is then in the new language: a choice confirms and goes back, as elsewhere (decision [D-81](../decisions.md); until 4.3 the page stayed open and the child had to press Back as well). The language in use is a choice like the others and goes back too. A language the core refuses (no catalog for it) changes nothing and the page stays open, still saying "Now:" with the old language. Back leaves without a change. "Now: Deutsch" stands under the title, because the focus moves away from the language in use; the page opens with the focus on it. The order is the translator's, by language code.

## Tests

`test_screen_language`: every language by its own name, the focus on the one in use and following it, choosing through the core and going back, a refused language keeping the page open, the page asking the core only, choosing the one in use, the SMS language staying, touch, Back changing nothing, a language from the card, many languages scrolling to the last, a long name, layout in four languages, pictures in English and German.
