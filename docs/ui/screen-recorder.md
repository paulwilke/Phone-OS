# The voice recorder's page

Code: `src/apps/recorder/RecorderView.{h,cpp}` in the frame `src/ui/screens/AppHostScreen.h`; tests in `test/test_screen_recorder/`. The page behind the tile **Recorder** on the child's page of the home screen ([screen-home.md](screen-home.md)), there only when the build has the recorder and the parents switched it on (D-77). What the recorder does underneath is [../apps/recorder.md](../apps/recorder.md).

## The views

| View | Shows | Keys |
|---|---|---|
| the list | the title **Voice recorder**, under it how the last recording ended (for example "A call came. The recording is saved."), then **Record a minute**, **Record nonstop** and the recordings, the newest first, each as its date and time with its length ("17.12. 14:30  1:00") | Select or a tap on a row: starts a recording or opens the recording; Back leaves the page |
| a minute running | **Recording**, "ends in 0:50" in steps of 10 seconds, "Each press adds a minute" | **+1 min** (Select) or a tap anywhere: a minute more; **Stop** (Back): ends and keeps it |
| nonstop running | **Recording**, "0:30 recorded" | **Stop** (Back) |
| a playback | **Playing**, the time played and the length; **Volume** with seven boxes and the buttons **Quieter** and **Louder**, as in a call (`src/ui/VolumeRow.h`) | **Stop** (Back); Up/Down or a tap on a button: one step of volume |
| a recording | its date, time and length as the title; **Play**, **Delete** | Back: to the list |
| the question | **Delete this recording?**; **Yes, delete** and **Keep**, the selection on Keep | Back: to the recording; **Yes, delete**: to the list. If the card refuses, the recording stays listed and the list says "The recording could not be deleted. Please try again." (issue 109) |

While something records or plays, every other key does nothing: a stray key must not leave the page and end the recording. The page keeps the device from locking itself meanwhile, and the time until it locks starts again when the recording ends, so that the child can read how it ended. A call, the lock, the home key and leaving the page end a recording; what was recorded is kept.

## Tests

`test_screen_recorder`: the list; a minute with **Stop** and **+1 min** and the device kept awake; a press and a tap each adding a minute; nonstop without the minute key and Back ending it on the page; a stray key that does not leave; leaving the page keeping the recording; Back on the list leaving; the question before deleting with the selection on Keep; a delete the card refuses, said on the list, and the second try that works; the playback's volume with the arrow keys and taps on its buttons; every view inside the screen in every language. The scenario `sim/scripts/voice-recorder.txt` goes through the same in the simulator with a call in the middle.
