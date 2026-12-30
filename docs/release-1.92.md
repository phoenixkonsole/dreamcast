[English](#english) · [Deutsch](#deutsch)

Corrections since v1.91, and a much faster Sega Saturn emulator.

**Make your disc images again with this version**, otherwise the changes are not on them.

## English

- **Doom 3:** in the intro the hangar was without roof, rock walls, towers, railings, crates and lamps when the shuttle lands. All of it is there now. The rock around the hangar and other very large models are lit correctly, before they were almost black
- **Quake II** and **Kingpin:** every write to the memory card, also the automatic one at a change of the map, damaged other memory. In Kingpin the bar did not load any more with some memory cards. Corrected
- **Enemy Territory:** the game was silent in all versions since 1.7. Now it has sound. Loading takes about 15 seconds longer because of it, measured with an imitated drive
- **Medal of Honor** and **Spearhead:** look, speed, volume, music and subtitles are kept on the memory card (2 blocks)
- **Medal of Honor** and **Spearhead:** loading leaves more reserve in memory and tries again when the drive fails to read
- **Medal of Honor** and **Spearhead:** if the game stops, a blue screen says where. If only the picture hangs, also while loading, hold START + down + X + Y for a second. Please send a photo of it
- **Sega Saturn emulator:**
  - Moving 2D figures are no longer torn into stripes (Golden Axe: The Duel, Marvel Super Heroes, Sonic 3D), and Steep Slope Sliders shows its rider
  - Street Fighter Zero 2: figures no longer disappear when they are hit
  - New recompiler for the DSP of the Saturn. Sonic R, Shining Force III, Fighting Vipers and films run faster
  - 85 programs were tried: demos, films and homebrew, no full version of a game. The [README](../saturn/README.md) lists how fast each one is
  - Known: the second battle of Shining Force III mostly runs at 65 to 80 % of the speed
- **Nintendo 64 emulator (Nintendon't):** a fault that could send a game to the wrong place after a loop is corrected. One game no longer hangs, one no longer flickers black, colours from palettes are right, and it needs a little less computing time

### Please note

- Tested in the emulator Flycast only, not on a real console. Reports are welcome
- Everything else is as in [1.91](release-1.91.md)

## Deutsch

- **Doom 3:** Im Intro fehlten bei der Landung des Shuttles Dach, Felswände, Türme, Geländer, Kisten und Lampen des Hangars. Jetzt ist alles da. Der Fels um den Hangar und andere sehr große Modelle sind richtig beleuchtet, vorher waren sie fast schwarz
- **Quake II** und **Kingpin:** Jedes Schreiben auf die Memory Card, auch das automatische beim Kartenwechsel, beschädigte fremden Speicher. In Kingpin lud mit manchen Memory Cards die Bar nicht mehr. Das ist behoben
- **Enemy Territory:** Das Spiel war in allen Versionen seit 1.7 stumm. Jetzt hat es Ton. Das Laden dauert dadurch etwa 15 Sekunden länger, gemessen mit einem nachgeahmten Laufwerk
- **Medal of Honor** und **Spearhead:** Blickrichtung, Tempo, Lautstärke, Musik und Untertitel bleiben auf der Memory Card gespeichert (2 Blöcke)
- **Medal of Honor** und **Spearhead:** Das Laden hat mehr Speicherreserve und versucht es bei Lesefehlern erneut
- **Medal of Honor** und **Spearhead:** Bleibt das Spiel stehen, zeigt ein blauer Bildschirm die Stelle. Hängt nur das Bild, auch beim Laden, START + unten + X + Y eine Sekunde halten. Bitte ein Foto davon schicken
- **Saturn-Emulator:**
  - Bewegte 2D-Figuren sind nicht mehr in Streifen zerrissen (Golden Axe: The Duel, Marvel Super Heroes, Sonic 3D), und Steep Slope Sliders zeigt den Fahrer
  - Street Fighter Zero 2: Figuren verschwinden bei Treffern nicht mehr
  - Neuer Recompiler für den DSP des Saturn. Sonic R, Shining Force III, Fighting Vipers und Filme laufen schneller
  - 85 Programme sind ausprobiert: Demos, Filme und Homebrew, keine Vollversion eines Spiels. Die [README](../saturn/README.md) nennt das Tempo jedes Programms
  - Bekannt: Der zweite Kampf von Shining Force III läuft meist mit 65 bis 80 % des Tempos
- **Nintendo-64-Emulator (Nintendon't):** Ein Fehler, durch den ein Spiel nach einer Schleife an die falsche Stelle springen konnte, ist behoben. Ein Spiel bleibt nicht mehr stehen, eines flackert nicht mehr schwarz, Farben aus Paletten stimmen, und der Emulator braucht etwas weniger Rechenzeit

### Bitte beachten

- **Images mit dieser Version neu erstellen**, sonst sind die Änderungen nicht darauf
- Nur im Emulator Flycast getestet, nicht auf einer echten Konsole. Rückmeldungen sind willkommen
- Alles andere ist wie in [1.91](release-1.91.md)
