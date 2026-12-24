# Der Gerätecheck

Ein Durchgang am Schreibtisch, in dieser Reihenfolge, der zeigt, dass alles, worauf sich eine Familie verlässt, auf dem Gerät noch funktioniert: bevor das Telefon dem Kind gegeben wird, und nach einem Update. Er ist für die Firmware 4.4.1 geschrieben. Die Schritte brauchen etwa 20 Minuten, die freiwilligen etwa 10 mehr, das Lesen des Protokolls am Kabel (Block B) noch 5. Das ist die deutsche Fassung; maßgeblich ist die englische, [testing/device-check.md](../testing/device-check.md) (bei einem Unterschied gilt sie). Der längere Abnahmetest mit einer Spalte für Datum und Ergebnis ist [abnahmetest.md](abnahmetest.md).

Jeder zitierte Bildschirmtext steht so in den deutschen Katalogen (`lang/de.toml`, `lang/web/de.toml`): Das Gerät ist hier auf Deutsch gestellt. Die Zeilen des Protokolls sind immer englisch und stehen so in `src/` oder `device/`.

## Vorher

1. **Das Telefon eines Elternteils.** Seine Nummer ist ein Kontakt mit der Rolle **Elternteil** und dem Häkchen **SOS** (Reiter **Kontakte** der Elternseite). Es ist das Telefon, das Sie beim Check in der Hand halten.
2. **Alle anderen, die bei SOS angehakt sind,** wissen, dass ein Testtext kommen kann (nur für den freiwilligen Schritt 5b nötig).
3. **Elternwerkzeuge an** (`[features] parent_tools`, Reiter **Allgemein**, "Elternwerkzeuge"): Ohne sie gibt es keine Kacheln **Status** und **WLAN**. Soll das Kind sie nicht sehen, schaltet Schritt 10 sie wieder aus.
4. **Keine Schulzeit**, und kein Schulzeit-Fenster, das in der nächsten halben Stunde beginnt.
5. **Akku über 20 %**: darunter wird das WLAN verweigert ("Akku zu leer für WLAN").
6. **Das Web-Passwort** zur Hand (es steht in `secrets.toml` auf der Karte). Es kommt nie in die Notizen und nie in dieses Repository.
7. **Papier oder eine Notizdatei außerhalb des Repositorys**: zu jedem Schritt "ok" oder was Sie gesehen haben. Notizen und Protokolle enthalten Telefonnummern und bleiben außerhalb des Repositorys.

So wird das Gerät bedient: **zweimal ↵** entsperrt ("Zum Entsperren zweimal ↵ drücken"); **Zurück** auf dem Startbildschirm sperrt. Die erste Seite des Startbildschirms hat Telefon, Text, SOS, Eingang, Licht, Diktat (wenn eingeschaltet) und das Ausschalt-Symbol; die zweite Seite hat Netz, GPS, Uhr, Option, Lage, Tests, WLAN und Status. Ein Tippen auf die rechte Hälfte des Streifens unter den Kacheln zeigt die zweite Seite, auf die linke die erste.

## Block A. Am Schreibtisch

### 1. Start und Version

*Tun:* das Gerät mit dem kleinen Schalter rechts am Gehäuse einschalten.
*Muss passieren:* Das Startbild sagt "Phone OS", "T-Deck Pro MAX" und "Version 4.4.1". Danach zeigt der Sperrbildschirm den Namen des Netzes und nach etwa einer Minute "Verbunden" (nicht "Nicht verbunden").
*Dann:* entsperren, zweite Seite, Kachel **Status**. Die Seite sagt "Firmware: 4.4.1", "Kind: Alex" (der Name Ihres Kindes), "Kontakte: <n>" (so viele, wie Sie eingetragen haben) und "Abfragen: im Verlauf" (oder was Sie gewählt haben). Es darf **keine** Zeile "Konfiguration: 1 Problem" (oder "Probleme") dastehen: Sie hieße, dass die Karte nicht so gelesen wurde, wie sie beschrieben ist. Auf dieser Seite nicht ↵ drücken: Das schaltet die Sichtbarkeit der Abfragen weiter.

### 2. Sprache

*Tun:* zweite Seite, Kachel **Option**. Die Seite **Optionen** hat den Kasten **Sprache**; darauf ↵ drücken. Die Seite **Sprache** sagt "Jetzt: Deutsch" (die Sprache, die gerade gilt) und listet jede Sprache mit ihrem eigenen Namen: English, Deutsch, Français, Čeština, Slovenčina. Eine andere wählen.
*Muss passieren:* Das Gerät wechselt sofort und geht zurück auf die Seite **Optionen**, die jetzt in der neuen Sprache dasteht (Issue 112). Zurück zum Startbildschirm: Die Kacheln sind in dieser Sprache. Wieder auf die Seite und die Sprache des Kindes wählen.
*Hinweis:* Die Sprache hier umstellen und nicht später. Eine Änderung nach dem Speichern auf der Elternseite (Schritt 8) und vor dem nächsten Neustart gilt nur bis zu diesem Neustart, und das Protokoll sagt es mit einer Zeile `config:` (Issue 113, so gewollt).

### 3. Anrufe

*Einen Elternteil anrufen.* Erste Seite, Kachel **Telefon**: "Wen anrufen?" mit den Namen der Anrufknöpfe. Den Elternteil wählen. Die Seite sagt "Ruft an ...", und wenn er abnimmt, "Gespräch". In beide Richtungen sprechen. **Lauter** und **Leiser** drücken (oder die Tasten ▲ und ▼): Die Lautstärke ändert sich. **Auflegen** beendet das Gespräch.
*Gesperrt angerufen werden.* Auf dem Startbildschirm **Zurück** drücken: Der Sperrbildschirm kommt. Das Gerät vom Telefon des Elternteils anrufen. Es klingelt und zeigt "Eingehender Anruf" mit **Annehmen** und **Ablehnen**. Annehmen, sprechen, **Auflegen**.
*Muss passieren:* Beide Gespräche sind in beide Richtungen zu hören; nach dem Auflegen des zweiten ist **der Sperrbildschirm wieder da**, nicht der Startbildschirm.

### 4. Texte und die fertigen Nachrichten

*Senden.* Entsperren, Kachel **Text**: "An wen?". Den Elternteil wählen. Ohne Freitext sagt die Seite "Eine davon senden:" und listet sieben Nachrichten, zuerst "Brauche dich, hol mich ab" (D-74), dann "Ich bin unterwegs", "Ich bin angekommen", "Ruf mich bitte an", "Ich komme später", "OK", "Danke" (D-70). Mit Freitext ist die Seite die Tastatur, und die rechte Taste heißt **Vorlagen**: Sie öffnet dieselbe Liste. "Brauche dich, hol mich ab" wählen.
*Muss passieren:* der Hinweis "Nachricht ist raus"; das Telefon des Elternteils bekommt den Text, in der Sprache, die für Texte eingestellt ist (ohne Einstellung die Sprache des Kindes).
*Empfangen.* Auf dem Startbildschirm **Zurück** drücken, um zu sperren. Vom Telefon des Elternteils einen kurzen Text an das Gerät schicken.
*Muss passieren:* Das Gerät vibriert (wenn die Nachrichtenvibration an ist); der Sperrbildschirm sagt "1 neue Nachricht". Entsperren, Kachel **Eingang** ("Eingang  (O: Gesendet)"): der Text, unter "<Zeit> von <Elternteil>", mit **Antworten** und **Rückruf**. O drücken: "Gesendet  (O: Eingang)" zeigt "Brauche dich, hol mich ab", mit "angekommen", sobald das Netz es bestätigt hat.

### 5. SOS, ohne jemanden zu erschrecken

Ein Druck auf **SOS** startet sofort die Suche nach der Position und öffnet eine Auswahl mit einem Countdown. **Wählt niemand, geht der Notfall nach 40 Sekunden von selbst hinaus, an jeden Kontakt mit dem Häkchen SOS.** Wer die Seite verlässt (Zurück, **Abbrechen**, die Sperre), sendet nichts.

*5a. Die Seite (immer).* Kachel **SOS**. Die Seite sagt "Notfall in 40 s" und zählt herunter, darunter "Notfall! Hier bin ich", "Hol mich hier ab" und "Abbrechen". **Sofort Abbrechen drücken (oder die Taste 3).**
*Muss passieren:* Die Seite schließt, nichts wird gesendet: Das Telefon des Elternteils bekommt nichts, und **Eingang**, O, zeigt keinen neuen gesendeten Text.

*5b. Ein echtes Senden (freiwillig, nur wenn alle mit dem Häkchen SOS Bescheid wissen).* Kachel **SOS**, **Hol mich hier ab** wählen (Taste 2): Das ist der weniger erschreckende der beiden Texte. Das Gerät auf ein Fensterbrett legen.
*Muss passieren:* Die Seite zeigt "Ortung läuft", dann "Position gefunden" (ohne Satelliten geht es nach der Suchzeit weiter), dann "Gesendet" und "An <Elternteil>". Jeder Kontakt mit dem Häkchen SOS bekommt "Alex möchte abgeholt werden. Koordinaten hier:" mit einem Kartenlink, den Koordinaten und "auf <n> m genau", oder ohne Satelliten "Kein GPS-Empfang nach <n> s.". Das dauert zwischen 25 Sekunden und etwa zwei Minuten.

*Nicht echt getestet:* der Notfall, der nach 40 Sekunden von selbst hinausgeht, und die fünf Tipper in der Schulzeit (Schritt 9 zeigt diese Seite und verlässt sie ohne Tippen).

### 6. Das Diktiergerät (nur wenn es eingeschaltet ist)

Die Kachel **Diktat** gibt es nur mit `[recorder] enabled` (Reiter **Allgemein**, "Diktiergerät"). Oben ins Gerät sprechen: Dort ist das Mikrofon.

*Aufnehmen.* Kachel **Diktat**: Die Seite "Diktiergerät" listet "Eine Minute aufnehmen" und "Bis Stopp aufnehmen". "Eine Minute aufnehmen" wählen. Die Seite sagt "Aufnahme" und "Endet in" mit der restlichen Zeit; die rechte Taste heißt **+1 Min**, und die Seite sagt "Jeder Druck gibt eine Minute dazu". Einmal drücken: Die Zeit wächst um eine Minute. Ein paar Sekunden sprechen und **Stopp** (Zurück) drücken.
*Muss passieren:* "Die Aufnahme ist gespeichert."; die neue Aufnahme steht oben in der Liste, mit Datum und Uhrzeit.
*Abspielen.* Sie wählen, dann **Abspielen**. Die Seite sagt "Wiedergabe", mit den sieben Kästchen der Lautstärke und **Leiser** und **Lauter** (oder ▲ und ▼), wie im Gespräch. Sie hören sich selbst, und die Lautstärke ändert sich. Zurück hält an.
*Löschen.* Sie wählen, dann **Löschen**: "Diese Aufnahme löschen?" mit der Auswahl auf "Nein, behalten". "Ja, löschen" wählen: Die Aufnahme ist aus der Liste verschwunden.

### 6b. Die Bücher (nur wenn sie eingeschaltet sind)

Die Kachel **Bücher** gibt es nur mit `[reader] enabled` (Reiter **Allgemein**, "Bücher"), und sie braucht ein Buch auf der Karte (Schritt 8 fügt eines hinzu).

*Tun:* Kachel **Bücher**, ein Buch wählen. Die erste Seite nennt oben die Tasten: "Leertaste: vor, Shift: zurück". Ein paar Seiten mit der Leertaste und mit einem Tippen auf den unteren Teil der Seite vorblättern, mit einer Umschalttaste und mit einem Tippen auf das obere Drittel zurück. Mit **Bücher** verlassen und dasselbe Buch wieder öffnen.
*Muss passieren:* Jeder Druck blättert eine Seite; oben stehen der Name des Buchs und wie weit es gelesen ist; das Buch öffnet an der Stelle, an der Sie aufgehört haben.

### 7. Akku und Laden

*Tun:* Kachel **Status** ohne Kabel; dann das USB-Kabel einstecken und noch einmal hinsehen.
*Muss passieren:* ohne Kabel "Akku: <n>%" und "Restzeit: <h> h <m> min"; mit Kabel "Akku: <n>%, lädt" (oder ", voll am Kabel", wenn er voll ist) und "Restzeit: unbekannt". "Akku: unbekannt" heißt, dass die Ladeanzeige und die Spannung nicht zusammenpassen: notieren. Das Kabel wieder abziehen.

### 8. Die Elternseite über WLAN

*Tun:* zweite Seite, Kachel **WLAN**, **Zugangspunkt** wählen. Die Seite zeigt "Netz: ...", "Passwort: ..." und "Seite: http://...". Mit dem Telefon des Elternteils oder einem Computer in dieses Netz gehen (es hat kein Internet; das ist richtig), die angezeigte Adresse öffnen und mit dem Web-Passwort anmelden.
*Muss passieren:*
- Reiter **Status**: "Firmware" 4.4.1. **WLAN eingeschaltet lassen** startet die zehn Minuten neu, nach denen sich das WLAN selbst ausschaltet.
- Reiter **Kontakte**: Das Telefon des Elternteils hat die Rolle **Elternteil** und das Häkchen **SOS**.
- Reiter **Protokoll**: die neuesten Zeilen, darunter die Anrufe und Texte aus den Schritten 3 und 4.
- Die Auswahl **Sprache** der Seite schaltet ihre Wörter um.
- Sind die Bücher eingeschaltet: Reiter **Bücher**, **Bücher hinzufügen**, eine `.txt`- oder `.epub`-Datei wählen. Die Seite zählt hoch und sagt "<Name> ist auf dem Telefon."; die Kachel **Bücher** zeigt es.

*Schritt 9 vorbereiten.* Reiter **Schulzeit**, **Hinzufügen**: nur den heutigen Tag anhaken, **Von** die jetzige Uhrzeit, auf fünf Minuten abgerundet, **Bis** eine Viertelstunde später, **aktiv** anhaken, **Speichern**. Die Seite antwortet "Gespeichert. Wirkt nach dem Neustart." Reiter **Status**, **Neustart**. Das Gerät startet neu, und die Seite verliert die Verbindung.

### 9. Schulzeit

*Nach dem Neustart* warten, bis das Gerät wieder Netz hat (die Uhrzeit kommt aus dem Netz; ohne sie gibt es keine Schulzeit). Entsperren.
*Muss passieren:*
- Die Statusleiste oben sagt "Schulzeit".
- Kachel **Telefon**: der Hinweis "Schulzeit bis <Uhrzeit>", und keine Liste öffnet sich. Ist die 112 eingetragen, öffnet sich die Liste: Den **Elternteil** wählen, derselbe Hinweis erscheint, und nichts wird gewählt. **Nicht die 112 wählen.**
- Das Gerät vom Telefon des Elternteils anrufen: Es **klingelt nicht**; das Gerät zeigt "<Elternteil> will anrufen", und im **Eingang** steht "Verpasster Anruf von <Elternteil>".
- Kachel **SOS**: "Schulzeit bis <Uhrzeit>. Das Gerät ist gesperrt." und "Echter Notfall? 5 Mal tippen, jedes Mal höchstens 10 s nach dem letzten." **Nicht tippen.** Zurück drücken.
- Kachel **Diktat** (wenn eingeschaltet), "Eine Minute aufnehmen": "Nicht während der Schulzeit."
- Freiwillig: Ein Text vom Telefon des Elternteils kommt trotzdem an und vibriert.

### 10. Das Testfenster entfernen

*Tun:* Kachel **WLAN**, **Zugangspunkt**, wieder ins Netz gehen und anmelden. Reiter **Schulzeit**: das Testfenster **Entfernen** ("Diesen Eintrag entfernen?" mit Ja beantworten) und **Speichern** ("Gespeichert. Wirkt nach dem Neustart."). Soll das Kind die Kacheln **Status** und **WLAN** nicht sehen, auf **Allgemein** die **Elternwerkzeuge** ausschalten und **Speichern**. Nicht von der Seite aus neu starten: Das macht Schritt 11.

### 11. Aus- und einschalten

*Tun:* das USB-Kabel abziehen. Erste Seite, das **Ausschalt-Symbol**: Die Seite "Ausschalten" hat eine Zeile, **Ausschalten**. Sie wählen: Jetzt fragt die Seite "Ausschalten?", mit **Abbrechen** zuerst (dort steht die Auswahl) und **Ja, ausschalten**. **Ja, ausschalten** wählen.
*Muss passieren:* Der Bildschirm zeigt das Startbild mit "Ausgeschaltet" und behält es; keine Taste antwortet. (Mit eingestecktem Kabel steht neben **Ausschalten** "erst USB abziehen", und das Wählen bewirkt nichts: keine Frage, das Gerät bleibt an.)
*Dann:* mit dem Schalter rechts am Gehäuse einschalten. Nach etwa einer Minute "Verbunden"; entsperren: Die Statusleiste sagt nicht mehr "Schulzeit", und **Telefon** öffnet wieder "Wen anrufen?".

### 12. Der Notfunk (überspringen)

Der Notfunk ist seit 4.4.0 in der Firmware, ab Werk ausgeschaltet (`[features] radio`) und auf dem Gerät nicht geprüft. Er startet nur mit einem SOS, während es kein Mobilnetz gibt, und seine Prüfung braucht ein zweites MeshCore-Gerät: Das ist ein eigener Versuch (offener Punkt 9) und gehört nicht zu diesem Check. Den Funk ausgeschaltet lassen.

## Block B. Das Protokoll, am Kabel (5 Minuten)

*Tun:* das Gerät an den Computer stecken und das ganze Protokoll lesen. Das Öffnen der seriellen Schnittstelle startet das Gerät neu; das ist erwartet. Sagt `python3`, dass `serial` fehlt, stattdessen `~/.platformio/penv/bin/python` nehmen.

```bash
python3 scripts/deviceconfig.py read system.log --all > ~/device-check-system.log
grep -n -E "Boot: |Board: expander|Radio: |config: |Cellular: (network|IMS)|Modem sleeps|Recorder: |SOS |Call rejected in quiet hours|WEB: (restart|/config)|SD card: gone|reading a text failed" ~/device-check-system.log
```

Die Datei enthält Telefonnummern und Teile von Texten: außerhalb des Repositorys halten und löschen, wenn die Notizen fertig sind.

*Muss da sein,* zu jedem Start des Checks (Schritt 1, der Neustart in Schritt 8, der Start in Schritt 11 und der, den das Kabel eben ausgelöst hat):

| Zeile | Bedeutung |
|---|---|
| `Boot: started after ...` | warum das Gerät gestartet ist (D-76); **nie** "after a crash of the firmware" oder "after the watchdog" |
| `Board: expander answers, started` | der Port-Expander hat beim ersten Versuch geantwortet (D-75); "answers at the second try" funktioniert, kommt aber in die Notizen (offener Punkt 50); "silent at two tries" ist ein Fehler |
| `Radio: asleep, its supply stays on` | der Funkchip schläft und behält seine Versorgung (D-79, offener Punkt 51); **nie** "Radio: the chip did not go to sleep" |
| `Boot: the runtime runs, firmware 4.4.1` | die Version |
| `Cellular: network <Name>`, dann `Cellular: IMS registered`, dann `Modem sleeps` | das Netz, Anrufe bereit, das Modem schläft (offener Punkt 37) |

*Muss je einmal da sein,* aus den Schritten: `Call rejected in quiet hours: <Elternteil>` (Schritt 9); `WEB: /config/settings.toml written (<n> bytes)` zweimal (Schritte 8 und 10); `WEB: restart requested` (Schritt 8); mit Schritt 6 `Recorder: recording ...`, `Recorder: ... ended after <n> s: saved` und `Recorder: deleted ...`; mit Schritt 5b `SOS ping (pickup) started to <Elternteil>` und `SOS ping sent`.

*Darf nicht da sein:*
- **keine Zeile mit `config:`** (Issue 113: Die Einstellungen wurden bei jedem Start gelesen und nie überschrieben). Die einzige Ausnahme ist "config: settings.toml was written by the parents' page, a change is kept until the restart and not saved", wenn die Sprache nach Schritt 8 umgestellt wurde; das ist so gewollt. Jede andere Zeile `config:` kommt mit ihrer Uhrzeit in die Notizen.
- kein `SD card: gone`, kein `Recorder: the card refused a write`, kein `Recorder: the card stopped answering`, kein `samples lost` (offener Punkt 51);
- kein `Messages: reading a text failed`.

## Nach dem Check

Die Notizen dem Agenten geben; ein Schritt, der nicht geklappt hat, wird ein Issue mit dem, was Sie gesehen haben. Das Protokoll aus Block B beantwortet auch diese offenen Punkte in [open-points.md](../open-points.md) (englisch): 37 (das Modem schläft nach dem IMS), 49 (das Diktiergerät, Schritt 6), 50 (die Zeile des Port-Expanders) und 51 (der Funk schläft, die Karte). Die Prüfungen, die mehr als einen Schreibtisch brauchen (ein Start in einer Dose ohne Netz, ein Entladen bis zum Abschalten, die Loop-Zeile der Lage-Seite), stehen dort bei jedem Punkt.
