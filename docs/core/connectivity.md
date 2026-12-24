# Connectivity

Code: `src/app/Connectivity.{h,cpp}`; tests in `test/test_connectivity/`. How the device reaches the world, and the switches that decide it. Uses power, modem and clock ([hardware-capabilities.md](../hardware/hardware-capabilities.md)), the profile ([profile.md](profile.md)), notices ([notices.md](notices.md)), [power-coordination.md](power-coordination.md) and [wifi-controller.md](../web/wifi-controller.md).

## Cellular

`setCellularEnabled(on)` switches the modem's power. It is logged and shown as a notice; asking for the state it is in does nothing, and a switch the hardware refuses is logged and returns false (no notice: nothing happened). Either way the modem is **not asleep** afterwards — off or just started — which is told to PowerCoordination.

"Registered" is one definition in `Cellular.h`: powered, in a state past the search for a network, with an operator named.

## The radio

Starting the radio software belongs to the host. This component keeps the request: `requestRadioStart()` is refused when the radio is not available (`Profile::radioAvailable`: the parents allowed it or the emergency mode is on) or it runs already (then a stop that the host has not carried out yet is taken back, CON-29), and the host reads and clears it with `takeRadioStartRequest()` (true once per request), then attaches the radio with `setRadio()`. The radio never starts by itself.

`requestRestart()` only records the wish; the host restarts.

`requestRadioStop()` is the other direction: it asks the host to stop the radio when it runs (`takeRadioStopRequest()`, once per request), and the host detaches it with `setRadio(nullptr)`. A start the host has not taken yet is taken back.

**Save mode** is not something a person switches. It comes back with the radio (D-1, D-62) as the battery saving of the radio's emergency, and since D-67 it is **Wi-Fi off, modem off except for searches**: without a network the modem only costs battery, but the queued SOS text must not be lost. `EmergencyRadio` calls `enterSaveMode()` when the emergency begins and `leaveSaveMode()` when the SOS is ended (or the radio does not start). Entering remembers whether cellular was on and switches the modem **off at once**. A **search** (`searchNow()` from the radio page's control, and `poll()` by the timer `[radio] cellular_retry`, minutes, default 0 = never (D-68), at most 240) switches the modem on for at most `kSaveSearchWindowSeconds` (90); if it is not registered by then it is switched off again and the timer counts from that moment. **Once registered it stays on** for as long as it keeps the network: the queued SOS text leaves by SMS, and calls and texts work. A network lost again starts a new window of 90 seconds (the modem is on already), then off again. The searches switch the modem without a notice; the choice is that **switching cellular by hand is refused in both directions** while save mode holds (`setCellularEnabled` logs `Cellular on refused` / `Cellular off refused`), Wi-Fi on likewise; the radio page's control is the way. Leaving puts cellular back as it was before (a cellular the child had switched off is off again) and leaves no timer. **Power:** with the modem off between searches `PowerPolicy` lets the processor sleep (rule 4: a switched-off modem cannot lose a message; `Messaging::hasWork()` is false for a queued cellular-only text while the modem is off); during a search the modem has no network and so stays awake (rule 7). Time is the application's uptime in `poll()`, nothing sleeps for real. The old timed probe of the mobile network and the save-mode notices are not part of it. Tests: CON-20, CON-21, CON-23 to CON-27.

**Switching off takes time.** `Modem::shutdown()` returns at once, but the driver finishes its running command first, a search for operators up to two minutes, and `begin()` does nothing until then. From the order on the modem counts as off (`cellularEnabled()`, `registered()`); if it is wanted again before it is off, the wish is kept and carried out by `poll()` when it is, and a search counts its 90 seconds from there. The last wish counts. This holds for switching by hand, for save mode and for the emergency mode. Tests: CON-28, EMO-34 to EMO-36.

**The emergency mode** ([emergency-mode.md](emergency-mode.md), D-96) uses the same searches (`enterEmergencyMode()`, `leaveEmergencyMode()`), with four differences: a modem that has a network stays on and one without starts with a search; it searches by itself every `[radio] cellular_retry` minutes, or every 30 where the parents set none, unless `setAutomaticSearch(false)`; the modem may be switched by hand; and Wi-Fi, switched off at the beginning, may be switched on again. A modem switched off by hand comes back at each search for a visit of two minutes with the network it found, longer while the device needs it (`setModemNeeded`) and never while a text is being sent (`Modem::sending`). Without a network such a text prolongs a search by `kSendingSeconds` (120) only. While an SOS needs the modem (`setSosNeedsModem`: its page is open, it runs, or its text has not left), a search has no end, unless the radio's emergency of that SOS holds save mode as well. At the end cellular is on. These rules are pinned in `test_emergency_mode`.

## Wi-Fi

`setWifiMode(mode)` goes to the Wi-Fi controller, with one rule in front of it: **not on a nearly empty battery** — below 20 percent, unless a cable feeds the device (`WifiBatteryLow`, logged). An unknown battery level does not refuse.

Switching it **off** always works. Without a Wi-Fi capability nothing happens. Every request is logged ("Wi-Fi home network", "Wi-Fi access point failed", ...). `poll()` keeps the controller going.

## The network label

`networkLabel()` is data, not text: `Operator` (the name shortened for the status line, [operator-label.md](operator-label.md); it can be empty for a name that shortens to nothing, and the interface then says a generic word), `Radio` (no operator, the radio runs), `Connecting` or `None`. The interface words the last three. **`Connecting`** is a modem on its way: cellular on, the modem neither off nor in error, no operator, and either no network named since the modem was last switched on or the modem registered while the name has not come yet. A network lost after the first one is `None`, so that the child sees that nobody can reach the device (owner, 2026-10-08: after switching on, the status line said "Network" and "No calls yet" before the operator's name). `test_the_label_says_connecting_until_the_first_network_since_switching_on`.
