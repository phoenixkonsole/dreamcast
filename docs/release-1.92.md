[English](#english) · [Deutsch](#deutsch)

Corrections since v1.91, and a much faster Sega Saturn emulator.

**Make your disc images again with this version**, otherwise the changes are not on them.

## English

- **Doom 3:** in the intro the hangar was without roof, rock walls, towers, railings, crates and lamps when the shuttle lands. All of it is there now. The rock around the hangar and other very large models are lit correctly, before they were almost black
- **Doom 3:** the lift at the end of the first map had no doors and no cabin, one fell into its shaft and was stuck. It works now, and the next map starts. The door of the lift at the start of Underground opens, and the lift in Old Communications comes when it is called
- **Doom 3, full version:** on one player's computer the creator stopped with "Couldn't load default.cfg". That step now works in a folder of its own and tries twice. We could not reproduce the fault, so please tell us if it still happens
- **GDI images of all games:** they now have the layout of real discs (full length, sectors with error correction, program at the end), because they did not load on a Terraonion MODE and in Demul. Each GDI takes 1.2 GB now. Not yet confirmed on a MODE
- **Serious Sam:** reads a disc again when an old drive or a burnt CD-R gives an error, and says so if it cannot be read
- **Return to Castle Wolfenstein:** the intro of the episode Escape from the Castle needed more graphics memory than was reserved. That is probably why it did not run on real consoles, please test. New: aim help that can be switched off, and faster turning when the stick is held at its end
- **All games** name in the title or main menu who ported or made them for the Dreamcast. Doom 3, Wolfenstein, Serious Sam and the Saturn emulator also name the players who tested them. Thank you!
- **Quake II** and **Kingpin:** every write to the memory card, also the automatic one at a change of the map, damaged other memory. In Kingpin the bar did not load any more with some memory cards. Corrected
- **Enemy Territory:** the game was silent in all versions since 1.7. Now it has sound. Loading takes about 15 seconds longer because of it, measured with an imitated drive
- **Medal of Honor** and **Spearhead:** look, speed, volume, music and subtitles are kept on the memory card (2 blocks)
- **Medal of Honor** and **Spearhead:** nobody is stuck at a checkpoint with 10 health any more. After loading one has at least 50 of 100
- **Medal of Honor** and **Spearhead:** loading leaves more reserve in memory and tries again when the drive fails to read
- **Medal of Honor** and **Spearhead:** if the game stops, a blue screen says where. If only the picture hangs, also while loading, hold START + down + X + Y for a second. Please send a photo of it
- **Sega Saturn emulator:**
  - Moving 2D figures are no longer torn into stripes (Golden Axe: The Duel, Marvel Super Heroes, Sonic 3D), and Steep Slope Sliders shows its rider
  - Street Fighter Zero 2: figures no longer disappear when they are hit
  - Smoother films, much shorter pauses between menus and films, and the demo of Burning Rangers no longer nearly stops at the start of the mission
  - New recompiler for the DSP of the Saturn. Sonic R, Shining Force III, Fighting Vipers and films run faster
  - 85 programs were tried: demos, films and homebrew, no full version of a game. The [README](../saturn/README.md) lists how fast each one is
  - Known: the second battle of Shining Force III mostly runs at 65 to 80 % of the speed
- **Nintendo 64 emulator (Nintendon't):** a fault that could send a game to the wrong place after a loop is corrected. One game no longer hangs, one no longer flickers black, colours from palettes are right, and most games need a little less computing time. A sports game runs at 89 instead of 66 % of full speed on average, and the speed control no longer brakes some games into slow motion. Never run on a real console yet

### Please note

- Tested in the emulator Flycast only, not on a real console. Reports are welcome
- Everything else is as in [1.91](release-1.91.md)

## Deutsch

- **Doom 3:** Im Intro fehlten bei der Landung des Shuttles Dach, Felswände, Türme, Geländer, Kisten und Lampen des Hangars. Jetzt ist alles da. Der Fels um den Hangar und andere sehr große Modelle sind richtig beleuchtet, vorher waren sie fast schwarz
- **Doom 3:** Der Aufzug am Ende der ersten Karte hatte weder Türen noch Kabine, man fiel in den Schacht und steckte fest. Jetzt funktioniert er, und die nächste Karte startet. Die Tür des Aufzugs am Anfang von Underground öffnet sich, und der Aufzug in Old Communications kommt, wenn man ihn ruft
- **Doom 3, Vollversion:** Bei einem Spieler brach der Creator mit „Couldn't load default.cfg“ ab. Dieser Schritt läuft jetzt in einem eigenen Ordner und wird bei Bedarf wiederholt. Wir konnten den Fehler nicht nachstellen, also bitte melden, falls er noch auftritt
- **GDI-Images aller Spiele:** Sie sind jetzt aufgebaut wie echte Discs (volle Länge, Sektoren mit Fehlerkorrektur, Programm am Ende), denn im Terraonion MODE und in Demul luden sie nicht. Jedes GDI braucht nun 1,2 GB. Auf einem MODE noch nicht bestätigt
- **Serious Sam:** liest die Disc neu, wenn ein altes Laufwerk oder eine gebrannte CD-R einen Fehler meldet, und sagt es, wenn sie nicht lesbar ist
- **Return to Castle Wolfenstein:** Der Vorspann der Episode Escape from the Castle brauchte mehr Grafikspeicher, als reserviert war. Wahrscheinlich lief sie deshalb auf echten Konsolen nicht, bitte testen. Neu: abschaltbare Zielhilfe und schnelleres Drehen, wenn der Stick am Anschlag gehalten wird
- **Alle Spiele** nennen im Titel oder Hauptmenü, wer sie für die Dreamcast portiert oder gemacht hat. Doom 3, Wolfenstein, Serious Sam und der Saturn-Emulator nennen auch die Spieler, die getestet haben. Danke!
- **Quake II** und **Kingpin:** Jedes Schreiben auf die Memory Card, auch das automatische beim Kartenwechsel, beschädigte fremden Speicher. In Kingpin lud mit manchen Memory Cards die Bar nicht mehr. Das ist behoben
- **Enemy Territory:** Das Spiel war in allen Versionen seit 1.7 stumm. Jetzt hat es Ton. Das Laden dauert dadurch etwa 15 Sekunden länger, gemessen mit einem nachgeahmten Laufwerk
- **Medal of Honor** und **Spearhead:** Blickrichtung, Tempo, Lautstärke, Musik und Untertitel bleiben auf der Memory Card gespeichert (2 Blöcke)
- **Medal of Honor** und **Spearhead:** Niemand hängt mehr mit 10 Lebenspunkten an einem Speicherpunkt fest. Nach dem Laden hat man mindestens 50 von 100
- **Medal of Honor** und **Spearhead:** Das Laden hat mehr Speicherreserve und versucht es bei Lesefehlern erneut
- **Medal of Honor** und **Spearhead:** Bleibt das Spiel stehen, zeigt ein blauer Bildschirm die Stelle. Hängt nur das Bild, auch beim Laden, START + unten + X + Y eine Sekunde halten. Bitte ein Foto davon schicken
- **Saturn-Emulator:**
  - Bewegte 2D-Figuren sind nicht mehr in Streifen zerrissen (Golden Axe: The Duel, Marvel Super Heroes, Sonic 3D), und Steep Slope Sliders zeigt den Fahrer
  - Street Fighter Zero 2: Figuren verschwinden bei Treffern nicht mehr
  - Filme laufen flüssiger, die Pausen zwischen Menü und Film sind viel kürzer, und die Demo von Burning Rangers bleibt am Missionsbeginn nicht mehr fast stehen
  - Neuer Recompiler für den DSP des Saturn. Sonic R, Shining Force III, Fighting Vipers und Filme laufen schneller
  - 85 Programme sind ausprobiert: Demos, Filme und Homebrew, keine Vollversion eines Spiels. Die [README](../saturn/README.md) nennt das Tempo jedes Programms
  - Bekannt: Der zweite Kampf von Shining Force III läuft meist mit 65 bis 80 % des Tempos
- **Nintendo-64-Emulator (Nintendon't):** Ein Fehler, durch den ein Spiel nach einer Schleife an die falsche Stelle springen konnte, ist behoben. Ein Spiel bleibt nicht mehr stehen, eines flackert nicht mehr schwarz, Farben aus Paletten stimmen, und die meisten Spiele brauchen etwas weniger Rechenzeit. Ein Sportspiel läuft im Schnitt mit 89 statt 66 % des vollen Tempos, und die Taktregelung bremst manche Spiele nicht mehr in die Zeitlupe. Lief noch nie auf einer echten Konsole

### Bitte beachten

- **Images mit dieser Version neu erstellen**, sonst sind die Änderungen nicht darauf
- Nur im Emulator Flycast getestet, nicht auf einer echten Konsole. Rückmeldungen sind willkommen
- Alles andere ist wie in [1.91](release-1.91.md)
