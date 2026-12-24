# The page that sets the clock

Code: `src/ui/screens/SetClockScreen.{h,cpp}`, the keys `src/ui/Keypad.{h,cpp}` (shared with the number page); tests in `test/test_screen_set_clock/`, the scenario `clock-by-hand`. Date and time typed in by hand, for the device that has neither a mobile network nor satellites ([D-92](../decisions.md)).

**When it can be reached.** Only when the core allows it (`AppCore::clockMaySet()`): nobody has told the time for three minutes since the start (`kAskForTimeAfterSeconds`; it usually comes by itself), or the time was typed in and may hold a slip. Once the network or the satellites have told the time it may not be set, because school time rests on the clock. Two pages lead here, and nothing opens it by itself:

- the radio page, with the row "Set date and time", while the radio runs and the time is unknown;
- the clock page, with the soft key Set; there a time typed in can be corrected too.

**Ten digits in one fixed order**, `24.12.2026 01:45` (the century is given), on twelve large keys or the keyboard. The line above the field asks for the part that comes next, with an example. When all are typed, the date stands under the field in words ("Thursday", "December 24, 2026") under the question "Is this right?", so that a month taken for a day is seen before it is set.

**What a wrong time does** stands under the field while typing, where the profile allows the radio or while the emergency mode is on: other radios may not notice that this one is in range. Messages are not affected ([emergency-radio.md](../core/emergency-radio.md)).

A date or time that does not exist, or is outside 2020 to 2069, is refused with "That cannot be right", and the page stays. Set hands the wall clock time to `AppCore::setClockByHand`, which turns it into an instant with the device's zone, summer time included, and goes back; a time that a source told meanwhile is not overwritten.

Soft keys: Back or Delete; Set, once the digits are a time.

## Tests

`test_screen_set_clock`: the line above the field, the date in words and setting it, no word about the radio where it is not allowed, seven times that do not exist, too few and too many digits, delete and back, the keys by touch, empty on entering, a time that came meanwhile, every word in the five languages, pictures in English and German. The core's rule: `test_app_core` (APP-27 to APP-30).
