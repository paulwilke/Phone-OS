#pragma once

// Which apps a build carries (D-77). Each app is built in unless its flag is set to 0, like the languages
// (D-73): `-D PHONE_OS_APP_RECORDER=0` leaves the voice recorder out of the firmware, which is a stronger promise
// than a switch that is off ("there is no microphone code in this phone"). A build that has an app still shows
// it only when the parents switch it on in settings.toml.

#ifndef PHONE_OS_APP_RECORDER
#define PHONE_OS_APP_RECORDER 1
#endif

// The book reader (D-83): `-D PHONE_OS_APP_READER=0` leaves it out, its hyphenation tables with it.
#ifndef PHONE_OS_APP_READER
#define PHONE_OS_APP_READER 1
#endif

// Some app is built in: the core's services for apps exist.
#define PHONE_OS_ANY_APP (PHONE_OS_APP_RECORDER || PHONE_OS_APP_READER)
