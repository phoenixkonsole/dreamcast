[English](#english) · [Deutsch](#deutsch)

The full version of Doom 3 builds again, two new games, and an emulator for the 3DO.

**Make your disc images again with this version**, otherwise the changes are not on them.

## English

- **Doom 3, full version:** the creator stopped with "Couldn't load default.cfg", also in 1.92 and probably for everybody. The full version has a mark for program files in `game00.pk4`, and in our single archive that mark hid the whole game. Reproduced with the data of the demo and such a mark, and corrected. Thanks to Retro Gaming Systems for the log
- **Doom 3, full version:** without the patch 1.3.1 the creator says so at once. The game would stop at the start
- **Doom 3:** the title names Retro Gaming Systems as tester
- **New: Aliens versus Predator.** The Marine, Alien and Predator demos for the PC on one disc, the creator downloads all three. Films, music and multiplayer are missing, the full version of the game is not supported. The source code is (c) 1999-2000 Rebellion and for non-commercial use only. For adults only
- **New: Crazy Taxi 3.** The PC demo of 2004 with its own data in a program of our own: customers and groups, traffic, dash and drift, sound and music, at 50 to 60 pictures a second in the emulator. The creator shows the licence of the demo before it downloads it. The licence is strict and forbids passing the demo on and adapting it. Everybody decides for themselves whether the law of their country allows converting their own copy
- **New: 3DO emulator.** Homebrew, demos and your own discs of the 3DO, without a BIOS or firmware of the console: discs start with the free opera-boot. One image, several or a folder, with a list at the start. L + R + Start opens a menu: change the disc while the game goes on, start another game, or **save and load the state** of a game at any point (three slots, kept until the console is switched off). Saves of the games themselves go to the memory card. **All 82 homebrew games and demos measured in play hold full speed in the Flycast emulator.** For 33 heavy ones the processor of the 3DO gets less to do automatically, so they make fewer pictures than on a 3DO. Nothing was tried on a real Dreamcast, which may be slower, nor was the way through the lid or a game of two discs. The list is in [threedo/README.md](../threedo/README.md) (German). With parts of FreeDO and Opera, for non-commercial use only
- **Sega Saturn emulator:** Daytona USA CCE often showed only the displays on a plain colour during the race, in 1.92 too. By chance it could hit other games. Corrected
- **Sega Saturn emulator:** in Virtua Fighter 2 a voice called all the time during a fight, because some reads of the disc always returned the first part. It can concern other games too. Corrected
- **Sega Saturn emulator:** Sega Rally stayed black when its image had no music tracks. The creator now finds the CUE or CCD file beside a chosen BIN, IMG or ISO file, and says so when there are no music tracks
- **Sega Saturn emulator:** Stellar Assault SS starts, it stayed black before
- **Sega Saturn emulator:** the demo of Burning Rangers holds full speed 92 instead of 67 % of the time, and Fighting Vipers is faster. Equal pictures are not drawn twice any more, which helps many games with 20 or 30 pictures a second
- **Nintendo 64 emulator (Nintendon't):** the sound programs of seven more games run as code of the Dreamcast. Three games show 22 instead of 5, 33 instead of 12 and 25 instead of 8 pictures a second at their start. Many games need a little less computing time, and changes of scene and loading are faster. The sky was missing in some games. In others there was a frame at the edge of the picture, hidden parts shone through and lines were missing. Two racing games that share a graphics program run about twice as fast, but not at full speed everywhere. Not all games reach full speed
- **Sonic Heroes:** the repository has a converter for the files of the PC version and a viewer with motions, things in the level, sky, shadows and stereo music. One can walk through a level there, with rings, boxes and enemies. It is no complete game and not in the creator

### Please note

- Tested in the emulator Flycast only, not on a real console. Reports are welcome
- Everything else is as in [1.92](release-1.92.md)

## Deutsch

- **Doom 3, Vollversion:** Der Creator brach mit „Couldn't load default.cfg“ ab, auch in 1.92 und wahrscheinlich bei allen. In `game00.pk4` der Vollversion steckt eine Markierung für Programmdateien, und in unserem gemeinsamen Archiv versteckte sie das ganze Spiel. Mit den Daten der Demo und so einer Markierung nachgestellt und behoben. Danke an Retro Gaming Systems für das Protokoll
- **Doom 3, Vollversion:** Fehlt der Patch 1.3.1, sagt der Creator das sofort. Das Spiel würde sonst beim Start stehen bleiben
- **Doom 3:** Der Titel nennt Retro Gaming Systems als Tester
- **Neu: Aliens versus Predator.** Die Demos als Marine, Alien und Predator für den PC auf einer Disc, der Creator lädt alle drei herunter. Filme, Musik und Mehrspieler fehlen, die Vollversion des Spiels wird nicht unterstützt. Der Quellcode ist (c) 1999-2000 Rebellion und nur für nicht kommerzielle Nutzung. Nur für Erwachsene
- **Neu: Crazy Taxi 3.** Die PC-Demo von 2004 mit ihren eigenen Daten in einem eigenen Programm: Fahrgäste und Gruppen, Verkehr, Dash und Drift, Ton und Musik, mit 50 bis 60 Bildern je Sekunde im Emulator. Der Creator zeigt vor dem Herunterladen die Lizenz der Demo. Sie ist streng und verbietet, die Demo weiterzugeben und anzupassen. Ob das Recht des eigenen Landes die Umwandlung der eigenen Kopie erlaubt, entscheidet jeder selbst
- **Neu: 3DO-Emulator.** Homebrew, Demos und eigene Discs des 3DO, ohne BIOS und Firmware der Konsole: Discs startet das freie opera-boot. Ein Image, mehrere oder ein Ordner, mit einer Liste am Anfang. L + R + Start öffnet ein Menü: Disc wechseln, während das Spiel weiterläuft, ein anderes starten oder den **Spielstand an jeder Stelle sichern und laden** (drei Plätze, bis zum Ausschalten). Was die Spiele selbst sichern, landet auf der Memory Card. **Alle 82 Homebrew-Spiele und Spieledemos, die im Spiel gemessen sind, halten im Emulator Flycast das volle Tempo.** Bei 33 schweren bekommt der Prozessor des 3DO dafür automatisch weniger zu tun, sie zeigen also weniger Bilder als am Original. Auf einer echten Dreamcast, die langsamer sein kann, ist nichts getestet, ebenso wenig der Weg über den Deckel und ein Spiel auf zwei Discs. Die Liste steht in [threedo/README.md](../threedo/README.md). Mit Teilen von FreeDO und Opera, nur für nicht kommerzielle Nutzung
- **Saturn-Emulator:** Daytona USA CCE zeigte im Rennen oft nur die Anzeigen auf einfarbigem Grund, auch in 1.92. Zufällig konnte es auch andere Spiele treffen. Das ist behoben
- **Saturn-Emulator:** In Virtua Fighter 2 rief im Kampf ständig eine Stimme, weil manche Lesezugriffe auf die Disc immer den ersten Teil lieferten. Das kann auch andere Spiele betreffen. Behoben
- **Saturn-Emulator:** Sega Rally blieb schwarz, wenn das Image keine Musikspuren hatte. Der Creator findet jetzt die CUE- oder CCD-Datei neben einer gewählten BIN-, IMG- oder ISO-Datei und sagt es, wenn Musikspuren fehlen
- **Saturn-Emulator:** Stellar Assault SS startet, vorher blieb es schwarz
- **Saturn-Emulator:** Die Demo von Burning Rangers hält 92 statt 67 % der Zeit das volle Tempo, und Fighting Vipers ist schneller. Gleiche Bilder werden nicht mehr doppelt gezeichnet, das hilft vielen Spielen mit 20 oder 30 Bildern je Sekunde
- **Nintendo-64-Emulator (Nintendon't):** Die Tonprogramme von sieben weiteren Spielen laufen als Code der Dreamcast. Drei Spiele zeigen am Anfang 22 statt 5, 33 statt 12 und 25 statt 8 Bilder je Sekunde. Viele Spiele brauchen etwas weniger Rechenzeit, Szenenwechsel und Laden gehen schneller. In manchen Spielen fehlte der Himmel. In anderen gab es einen Rahmen am Bildrand, verdeckte Teile schienen durch, und Linien fehlten. Zwei Rennspiele mit demselben Grafikprogramm laufen gut doppelt so schnell, aber nicht überall mit vollem Tempo. Nicht alle Spiele erreichen das volle Tempo
- **Sonic Heroes:** Im Repository liegen ein Konverter für die Dateien der PC-Version und ein Betrachter mit Bewegungen, Dingen im Level, Himmel, Schatten und Stereomusik. Darin kann man durch ein Level laufen, mit Ringen, Kisten und Gegnern. Es ist kein vollständiges Spiel und nicht im Creator

### Bitte beachten

- **Images mit dieser Version neu erstellen**, sonst sind die Änderungen nicht darauf
- Nur im Emulator Flycast getestet, nicht auf einer echten Konsole. Rückmeldungen sind willkommen
- Alles andere ist wie in [1.92](release-1.92.md)
