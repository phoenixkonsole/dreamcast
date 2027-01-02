# Mega Drive, Mega CD und 32X auf der Dreamcast

Ein Emulator für Module des **Mega Drive** und des **32X** und für Discs des **Mega CD** (Sega CD) und des **CD 32X**. Er braucht **kein BIOS
und keine Firmware**: Was Spiele davon benutzen, ist hier neu geschrieben. Aus deinen Spielen macht der
[Creator](../tools/gdicreator/README.md#mega-drive-mega-cd-und-32x) eine Dreamcast-Disc. Spiele liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py SPIEL.md --megadrive ZIEL --gdi       # ein Spiel
python tools/gdicreator/gdicreator.py ORDNER --megadrive ZIEL --cdi         # viele, die Disc beginnt mit einer Liste
```

Lesbar sind `.md`, `.gen`, `.bin`, `.smd` und `.32x`, auch in ZIP-Dateien, und Discs als CUE mit BIN oder WAV, CCD mit IMG oder ISO. Bis zu
400 Spiele passen in die Liste. Gib nur Discs mit Spielen weiter, die du weitergeben darfst. Das Projekt hat mit Sega nichts zu tun.

## Bedienung

| Dreamcast | X | A | B | Y | L | R | Start |
|---|---|---|---|---|---|---|---|
| Mega Drive | A | B | C | Y | X | Z | Start |

Zwei andere Belegungen von A, B und C stehen im Menü. X, Y und Z gibt es nur mit dem Controller mit 6 Tasten, den man dort auch einschaltet.
Zwei Spieler, jeder Anschluss mit einem Controller zählt.

**L + R + Start** öffnet das Menü: Stand sichern und laden, Disc wechseln, Tasten, Controller, Bildhöhe, Punkte scharf, weich oder mit Rasterzeilen, neu starten,
anderes Spiel. Texte auf Deutsch oder Englisch, je nach Sprache der Konsole.

**Discs wechseln:** Der Menüpunkt zeigt alle Discs für das Mega CD, die auf derselben Dreamcast-Disc liegen. Nach der Wahl ist für das Spiel
zwei Sekunden lang der Deckel offen, dann liegt die neue Disc darin. Einen echten Deckel zu öffnen und eine zweite Dreamcast-Disc einzulegen
ist auch vorgesehen, aber noch auf keiner Konsole probiert.

Was Spiele im Modul oder im Speicher des Mega CD sichern, landet zwei Sekunden nach dem letzten Schreiben auf der Memory Card. Alle Discs
teilen sich einen Speicher, wie auf der Konsole.

**Spielstände an beliebiger Stelle** (Savestates) gehen auf allen vier Systemen, mit drei Plätzen je Spiel. Links und rechts wählt den Platz. Sie liegen
im Arbeitsspeicher, bis die Konsole ausgeht oder ein anderes Spiel startet. Bis 100 000 Bytes und wenn genug frei ist, kommen sie auch auf die Memory Card; das
reicht für die meisten Spiele des Mega Drive (in der Mitte 13 KB, also rund 27 Blöcke), für viele des Mega CD und 32X aber nicht (bis 550 KB).
Was im Modul gesichert ist, gehört zum Stand. Der Speicher des Mega CD gehört nicht dazu, weil alle Discs ihn teilen. Ein Stand passt nur zu demselben
Spiel, derselben Disc und meist nur zur selben Fassung des Emulators.

## Technik

| Teil | Lösung |
|---|---|
| 68000, zweimal | Recompiler nach SH-4 (`sys/m68kjit.c`, `sys/m68kjit_asm.S`), daneben der Interpreter C68K aus Yabause (`sys/m68k.c`) für Seltenes und für den PC |
| SH-2, zweimal | eigener Recompiler (`sys/sh2jit.c`, `sys/sh2jit_asm.S`) und Interpreter (`sys/sh2.c`). Auch Programme im Cache-RAM werden übersetzt |
| Z80 | eigener Interpreter (`sys/z80.c`) |
| Bild | die CPU malt Zeile für Zeile ein Bild mit 8 Bit, der PowerVR färbt es mit der Palette und vergrößert es; nur wenn ein Spiel die Farben zu oft im Bild ändert, sind es 16 Bit (`sys/vdp.c`, `sys/dc_video.c`). Das Bild des 32X ist eine eigene Textur davor oder dahinter |
| Unverändertes | Eine Zeile des Mega Drive wird nur neu gemalt, wenn sich Speicher oder Register seit dem letzten Mal geändert haben, und nur geänderte Reihen gehen in den Bildspeicher. Das Bild des 32X geht nur dorthin, wenn das Spiel die Bildpuffer getauscht hat |
| Ton | YM2612, PSG, PCM des Mega CD und PWM des 32X werden gerechnet, zwei Stimmen des AICA spielen einen Ring. Musikspuren spielt das Laufwerk |
| 32X | `sys/mars.c`: Register, DMA über das FIFO, PWM, beide SH-2 abwechselnd in kurzen Schritten |
| Mega CD | `sys/cd.c`: Gate Array, Speicher in beiden Aufteilungen, Drehen und Vergrößern, Ausdehnen der Schrift, Laufwerk |
| BIOS | `sys/cdbios.c` beantwortet die dokumentierten Aufrufe an Laufwerk, CDC und Speicher; `sys/firmware` hält kleine eigene Programme für den Start |
| Warten | Schleifen, die nur auf eine Antwort warten, werden erkannt und übersprungen, auch über beide Prozessoren hinweg. Beim SH-2 führt `sys/sh2spin.c` eine Runde auf Probe aus: Ändert sie nichts, ruht der Prozessor, bis sich einer der gelesenen Werte ändert. Ein Zähler, der in jeder Runde eins weiter geht und den in der Schleife niemand auswertet, stört dabei nicht, er läuft im Schlaf weiter. Nach einem Interrupt ruht er weiter, wenn alles ist wie vorher (beides nach dem Vorbild des Saturn-Emulators) |
| Spielstände | `sys/state.c`: Jeder Teil nennt einmal, woraus er besteht, das gilt fürs Sichern und Laden |

Kommt die Konsole nicht nach, lässt sie bei Spielen für Mega Drive und Mega CD Bilder aus. Beim **32X** lässt sie erst jedes zweite Bild aus,
dann bekommen die beiden SH-2 weniger Takte, im äußersten Fall nur **25 %** der echten, zuletzt fallen bis zu fünf von sechs Bildern weg. Zeit und Ton des
Mega Drive laufen dabei weiter. Ein Spiel, das die SH-2 voll ausnutzt, berechnet dann aber weniger Bilder als auf einer echten Konsole. Volles
Tempo in der Tabelle heißt beim 32X also nicht, dass die SH-2 mit vollem Takt laufen.

## Stand

Gemessen in Flycast, 145 frei erhältliche Titel: Spiele, Demos, Lehrbeispiele und Testprogramme aus öffentlichen Quellen, dazu eine eigene Disc für den Wechsel.
„Tempo“ ist die Geschwindigkeit des Spiels gegenüber dem Original, „Bilder“ sagt, wie viele davon je Sekunde zu sehen sind (Original: 60).

| System | Titel | volles Tempo (ab 99 %) | Bilder je Sekunde |
|---|---|---|---|
| Mega Drive | 126 | 126 | 123 Titel mit 57 bis 60, die übrigen 42 bis 56 |
| Mega CD | 8 | 8 | 59 bis 60, `transforms` 54 |
| 32X | 9 | 9 | vier Titel mit 57 bis 59, die übrigen 30 bis 41 |
| CD 32X | 2 | 2 | 19 und 29 |

Das 32X ist am schwersten. Reicht die Zeit nicht, lässt der Emulator erst Bilder aus und drosselt dann die beiden SH-2, höchstens auf 12 % ihres Taktes.
Das Spiel bleibt im Takt, sein 32X-Bild wird aber seltener neu gezeichnet als auf dem Original:

| Titel | Tempo | Bilder | Takt der SH-2 |
|---|---|---|---|
| `fighting_3d` | 100 % | 59 | 100 % |
| `pail`, `raintown` | 100 % | 58 | 100 % |
| `gema_32x` | 100 % | 57 | 100 % |
| `tideline` | 100 % | 41 | 59 % |
| `powder_riot` | 100 % | 39 | 81 % |
| `shinrinx` | 100 % | 37 | 52 % |
| `noudar` | 100 % | 34 | 80 % |
| `marsiano_32x` | 100 % | 30 | 78 % |
| CD 32X: `marsiano_marscd` | 99,7 % | 29 | 20 % |
| CD 32X: `gema_marscd` | 99,5 % | 19 | 17 % |

Der Takt ist der Durchschnitt im Spiel. Von diesen 145 Titeln bleibt keiner unter vollem Tempo. Auf dem Mega CD zeigt `transforms`
54 Bilder je Sekunde, weil es ohne Pause das ganze Bild dreht.

### Module für das 32X aus dem Handel

Dazu kommen 39 Module für das 32X: Spiele aus dem Handel, drei Prototypen, eine Demo und die Prüf- und Beispielprogramme von Sega. Sie liegen nicht bei.
Alle 39 starten und zeigen richtige Bilder. Gespielt wurden nur die ersten 20 bis 50 Sekunden nach einem festen Ablauf von Tasten, keines bis zum Ende.
34 von 39 halten das Tempo (ab 99 %). Gemessen in Flycast, jeweils die zweite Hälfte des Laufs:

| Titel | Tempo | Bilder je Sekunde | Takt der SH-2 |
|---|---|---|---|
| After Burner Complete | 100 % | 52 | 55 % |
| BC Racers | 100 % | 21 | 12 % |
| Beispiel Gnu Sierra | 100 % | 46 | 96 % |
| Beispiel Pharaoh | 100 % | 60 | 100 % |
| Beispiel Runlength Mode | 100 % | 60 | 100 % |
| Beispiel Texture Test | 100 % | 60 | 100 % |
| Blackthorne | 100 % | 31 | 26 % |
| Brutal Unleashed: Above the Claw | 100 % | 60 | 100 % |
| Chaotix | 100 % | 30 | 15 % |
| Cosmic Carnage (Cyber Brawl) | 100 % | 34 | 32 % |
| Doom | 100 % | 37 | 68 % |
| ECCO the Dolphin, CinePak-Demo | 100 % | 60 | 100 % |
| Golf Magazine: 36 Great Holes | 100 % | 30 | 38 % |
| Kolibri | 100 % | 30 | 16 % |
| Mars Check Program Set 1 | 100 % | 56 | 88 % |
| Mars Check Program Set 2 | 100 % | 60 | 100 % |
| Metal Head | 100 % | 11 | 12 % |
| NBA Jam Tournament Edition | 100 % | 56 | 91 % |
| NFL Quarterback Club | 100 % | 35 | 45 % |
| Parasquad (Zaxxon's Motherbase 2000) | 100 % | 33 | 40 % |
| Pitfall: The Mayan Adventure | 100 % | 32 | 58 % |
| Primal Rage | 93 % | 17 | 13 % |
| RBI Baseball '95 | 100 % | 35 | 61 % |
| Shadow Squadron (Stellar Assault) | 100 % | 36 | 54 % |
| Soulstar X (Prototyp) | 100 % | 30 | 14 % |
| Space Harrier | 99 % | 20 | 14 % |
| Star Trek: Starfleet Academy | 100 % | 58 | 95 % |
| Star Wars Arcade | 87 % | 11 | 12 % |
| T-Mek | 95 % | 14 | 16 % |
| Tempo | 100 % | 34 | 50 % |
| The Amazing Spider-Man: Web of Fire | 100 % | 33 | 24 % |
| Toughman Contest | 100 % | 30 | 39 % |
| Virtua Fighter | 100 % | 30 | 19 % |
| Virtua Hamster (Prototyp) | 100 % | 39 | 74 % |
| Virtua Racing Deluxe | 100 % | 60 | 100 % |
| World Series Baseball | 100 % | 36 | 37 % |
| WWF Raw | 98 % | 29 | 25 % |
| WWF WrestleMania: The Arcade Game | 93 % | 54 | 89 % |
| X-Men (Prototyp) | 100 % | 32 | 29 % |

Ein Takt unter etwa 40 % heißt: Das Spiel bleibt im Takt, aber sein 32X-Bild ruckelt deutlich. Shadow Squadron steht am Ende des
Laufs noch vor dem Start, Brutal, NBA Jam, Virtua Racing und WWF Raw in einem Menü: Im Spiel selbst können sie langsamer sein. Den Cache der SH-2 bildet der Emulator absichtlich nicht nach,
das „Mars Check Program“ bleibt deshalb bei Nummer 128 und 129 von 161 stehen. Nummer 1 bis 127 laufen ohne Fehler, ab 130 ist nichts geprüft.

<details><summary>Die 126 Titel für das Mega Drive</summary>

`2048`, `asteroidsSegaGenesis_Asteroids`, `BoingSGDK`, `exampleSGDKPlatformer`, `firebrawl`, `gema_md`, `Gnome-Runner`, `GoblinSGDK`, `hugpunx`, `jmp_deflection`, `KleleAtoms-MD`, `marsiano_md`, `masiaka`, `MegaDriving_lou_00_turns`, `MegaDriving_lou_01_basic_road`, `MegaDriving_lou_02_hills`, `MegaDriving_lou_03_hilly_road`, `MegaDriving_lou_04_colors`, `MegaDriving_lou_05_sprites`, `MegaDriving_lou_06_steering`, `MegaDriving_lou_experimental`, `MegaDriving_mesozoic_MesozoicWorld`, `MegaDriving_spacer_SpacerHarry`, `MegaDriving_spacer_SpacerHarry2`, `MegaDriving_spacer_SpacerHarryCC`, `MegaDriving_streeter_01_tile_test`, `MegaDriving_streeter_02_curvy`, `MegaDriving_streeter_03_luts`, `MegaDriving_streeter_04_drive`, `MegaDriving_streeter_UTIL_test_proj`, `megatetris_ascii`, `Minesweeper-MD`, `quantum-burst_game`, `raycasting`, `Sega-Genesis-CHIP-8`, `sgdk_advanced_sprites-sharing-tiles`, `sgdk_advanced_tile-animation`, `sgdk_basics_hello-world`, `sgdk_basics_image`, `sgdk_basics_pools`, `sgdk_benchmark`, `sgdk_bitmap_cube-3D`, `sgdk_bitmap_partic`, `sgdk_demo_bad-apple`, `sgdk_demo_starfield-donut`, `sgdk_flash-save`, `sgdk_fx_h-int_scaling`, `sgdk_fx_h-int_wobble`, `sgdk_fx_hilight-shadow`, `sgdk_fx_scroll_linescroll`, `sgdk_fx_silhouette`, `sgdk_fx_sprite-masking`, `sgdk_game_gentris`, `sgdk_game_platformer`, `sgdk_game_sonic`, `sgdk_joy-test`, `sgdk_linkcable_pacman`, `sgdk_megawifi_basic`, `SGDK_Scrolling_01_SimpleScrolling`, `SGDK_Scrolling_EndlessScroll_DOS`, `SGDK_Scrolling_EndlessScroll_example`, `SGDK_Scrolling_HScroll`, `SGDK_Scrolling_HScrollDec`, `SGDK_Scrolling_HScrollLine`, `SGDK_Scrolling_HScrollTiled`, `SGDK_Scrolling_RotatePy_rotate_-5_to_5`, `SGDK_Scrolling_RotatePy_rotate_2_degrees`, `SGDK_Scrolling_RotatePy_rotation_and_translation`, `SGDK_Scrolling_Rotation`, `SGDK_Scrolling_RotationDual`, `SGDK_Scrolling_RotationDualPrecalc`, `SGDK_Scrolling_RotationWithBackground`, `SGDK_Scrolling_ScrollingWithCamera`, `SGDK_Scrolling_VScrollTiled`, `SGDK_Scrolling_waves_ex1`, `SGDK_Scrolling_waves_ex2`, `sgdk_snd_sound-test`, `sgdk_snd_xgm-player`, `sgdk_sys_console`, `sgdk_sys_multitasking`, `sgdk_tiled_tmx-map`, `sgdk_tiled_tmx-objects`, `sgdk_tiled_tmx-simple-collisions`, `sgdkplaformer2`, `SGDKRocks_01_basic_sprite`, `SGDKRocks_02_basic_joypad`, `SGDKRocks_03_text_and_logging`, `SGDKRocks_04_mouse`, `SGDKRocks_05_menacer_basic`, `SGDKRocks_05_menacer_collision`, `SGDKRocks_05_menacer_flash`, `SGDKRocks_05_menacer_full`, `SGDKRocks_06_sprite_sheet`, `SGDKRocks_07_simple_collision`, `SGDKRocks_08_justifier`, `SGDKRocks_09_phaser`, `SGDKRocks_10_low_level_sprites_anim`, `SGDKRocks_10_low_level_sprites_basic`, `SGDKRocks_10_low_level_sprites_large`, `SGDKRocks_11_low_level_background_basic`, `SGDKRocks_11_low_level_background_smoother`, `SGDKRocks_12_networking_csharp_simple_sega_client`, `SGDKRocks_12_networking_rust_simple_sega_client`, `SGDKRocks_12_networking_rust_spritetest`, `SGDKRocks_12_networking_rust_test128_client`, `SGDKRocks_aimtest`, `SGDKRocks_SGDKRocks`, `SGDKRocks_shipttest`, `SGDKRocks_ShmupBossLowLevel`, `snake`, `taller-megadrive_samples_backgroundssample`, `taller-megadrive_samples_inputasyncsample`, `taller-megadrive_samples_inputsample`, `taller-megadrive_samples_soundsample`, `taller-megadrive_samples_spritessample`, `tetris_sergiss`, `tetrismd`, `titan256c`, `TownQuest`, `ym2020`, dazu aus retro-homebrew-games `battle-4tris`, `breakout`, `pong`, `snake`, `space-shooter` und `tank-battle`

</details>

Auf einer **echten Konsole ist nichts davon getestet**. Flycast rechnet den Cache kaum mit, eine echte Dreamcast kann also langsamer sein.
Unter 100 % Tempo hat der Ton Lücken. Den Klang hat noch niemand mit den Ohren geprüft. Spiele aus dem Handel
sind nur für das 32X getestet, für Mega Drive und Mega CD nur Homebrew, Demos und eigene Testprogramme.

Das fehlt:

- der SVP und andere Zusatzchips in Modulen (der übliche Mapper für mehr als 4 MB geht)
- die großen EEPROMs in Modulen; SRAM und serielle EEPROMs von 24C02 bis 24C16 gehen
- Maus, Lichtpistole, Team Player und das Modem
- CD+G
- Entwickler-Funktionen des echten BIOS, die nirgends beschrieben sind. Eine Disc, die in das echte BIOS hineinspringt, läuft nicht

## Bauen und prüfen

```sh
source $KOS_BASE/environ.sh
make -C megadrive                   # build/megadrive/megadrive.elf
make -C megadrive creator           # Programm und Bootsektor für den Creator
make -C megadrive/tests             # Fassung für den PC, macht Bilder
build/megadrive/host SPIEL -n 600 -s 300,600 -o ZIEL -k "120:start 300-360:a"
build/megadrive/host SPIEL -q 400                 # sichert und lädt bei Bild 400: Läuft danach alles gleich?
qemu-sh4 build/megadrive/jit68 1 4000            # Zufallsprogramme: Recompiler des 68000 gegen den Interpreter
qemu-sh4 build/megadrive/jitsh2 1 1200           # dasselbe für den SH-2
python3 megadrive/tests/swapdisc/make.py ZIEL    # zwei eigene Discs mit Musik für den Disc-Wechsel
megadrive/tests/measure.sh ZIEL NAME 32 SPIEL... # Tempo und Bilder in Flycast, drei zugleich
python -m pytest tools/gdicreator/tests/test_megadrive.py
```

Bei Discs des CD 32X will die PC-Fassung `CD32X=1` in der Umgebung. `STATS=1` schreibt Zeiten auf die serielle Schnittstelle, `PROFILE=n` misst
die letzten Bilder vor Bild n, `KEYS="300:start 500:a"` drückt Tasten im Spiel, `HANDS="3000:menu 5000:down"` am Controller.

## Lizenz

GPL v2 oder neuer. C68K: (c) 2003-2004 Stéphane Dallongeville, aus Yabause. Schrift: SGDK, (c) 2025 Stéphane Dallongeville, MIT. Die
Beschreibungen der BIOS-Aufrufe stammen aus der Dokumentation von megadev (MIT).
