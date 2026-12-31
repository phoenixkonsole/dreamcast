# 3DO auf der Dreamcast

Ein Emulator, der Programme für den 3DO auf der Dreamcast startet. Er braucht **kein BIOS und keine Firmware** des Originals: Discs startet das
freie [opera-boot](https://github.com/trapexit/opera-boot). Aus deinen Images macht der [Creator](../tools/gdicreator/README.md#3do-1) eine
Dreamcast-Disc. Spiele liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py DISC.iso --threedo ZIEL --gdi      # eine Disc
python tools/gdicreator/gdicreator.py ORDNER --threedo ZIEL --gdi        # viele, die Disc beginnt mit einer Liste
```

Lesbar sind `.iso`, `.bin`, `.img` und `.cue`, einzeln, in ZIP-Dateien oder in Ordnern. Gib nur Discs mit Spielen weiter, die du weitergeben
darfst. Das Projekt hat nichts mit The 3DO Company oder Panasonic zu tun.

**Nur für nicht kommerzielle Nutzung.** So verlangt es die Lizenz von FreeDO und Opera, aus denen Teile stammen, siehe [unten](#herkunft-und-lizenz).

## Bedienung

| Dreamcast | Vorgabe | umgestellt |
|---|---|---|
| A, B, X | A, B, C | B, C, A |
| Y | X (Stop) | X (Stop) |
| Start | P (Play/Pause) | P |
| L, R | L, R | L, R |

Der Stick wirkt wie das Steuerkreuz. Zwei Controller gehen.

**L + R + Start** öffnet das Menü: Disc wechseln, anderes Spiel starten, Tasten, Bild weich oder scharf, 50 oder 60 Hz, Neustart. Texte auf
Deutsch oder Englisch, je nach Sprache der Konsole. Was Spiele im Speicher des 3DO sichern, landet auf der Memory Card in A.

### Discwechsel

- **Im Menü:** „Disc wechseln“ legt eine andere Disc aus der Liste ein, das Spiel läuft dabei weiter. Das ist für Spiele mit mehreren Discs
  gedacht. „Anderes Spiel starten“ beginnt von vorn.
- **Am Deckel:** Disc tauschen und zumachen. Danach fragt der Emulator, ob das Spiel mit der neuen Disc weitergehen oder die Disc starten soll.

Wechsle dann, wenn das Spiel danach fragt. Wer während eines Films oder beim Laden wechselt, bekommt Lesefehler, wie am echten 3DO.
Geprüft mit Sampler-Discs: Nach dem Wechsel lädt das Programm von der neuen Disc genauso viel wie ohne Wechsel. Ein Spiel mit zwei Discs stand zum
Testen nicht zur Verfügung, und den Deckel kann Flycast hier nicht nachstellen.

## Stand

Das Ziel war volles Tempo überall. **Erreicht ist es nicht:** Die meisten Titel laufen voll, schwere 3D-Spiele nicht.

Gemessen in Flycast mit 100 Titeln: freie Homebrew (\*) und offizielle Demo- und Sampler-Discs, je 45 Sekunden Rechenzeit ab einer Stelle im
Spiel oder in seiner Demo. 100 % heißt: 60 (PAL: 50) Halbbilder des 3DO in jeder Sekunde. In Klammern steht das mittlere Tempo in Prozent, einzelne
Sekunden können darunter liegen. Die Zahlen gelten nur für die gemessene Stelle, ganze Spiele hat niemand durchgespielt.

83 davon sind Spiele:

| Tempo | Spiele |
|---|---|
| voll (97 % und mehr) | **48**: 3DO Breakout\*, Alone in the Dark, Astropatank\*, Biofury\*, Bizarro Untergrund\*, Chiki Chiki Machine Mou Race 2, Cyberia, Dragon's Lair, Evil Australians\*, Flying Nightmares, Gex, Heli Copt3rs\*, HouseKeeper, Icebreaker, Jingles Defense\*, KillMinds\*, Lycanthropy\*, MegaRace, Megadas, Montana Jones, Noggin Knockers 2\*, Noggin Knockers\*, Out of This World, PO'ed, Phoenix 3, Pinball, Puzzle Bobble, Shanghai, Soccer Kid, Sotsugyou: Graduation, Space Ace, Space Cadet Pinball\*, Space II\*, Starblade, Super Street Fighter II X, Syndicate, T&E VR Golf Masters, Tetris 1H\*, Tetris 2\*, The Daedalus Encounter, Theme Park, Trip'D, V Goal Soccer '96, Vector Vigil\*, WD\*, Warp World, Yu Yu Hakusho, Yuujou Densetsu: The Doraemons |
| 90 bis 96 % | **10**: Alone in the Dark 2 (93), AutoBahn Tokio (91), BattleSport (94), Perfect World (91), Pretty Soldier Sailor Moon S (92), Pro Yakyuu Virtual Stadium (92), Sewer Shark (92), Star Control II (93), Stellar 7: Draxon's Revenge (95), Wolfenstein 3D (92) |
| 75 bis 89 % | **9**: Ballz (75), Captain Quazar (88), Gridders (85), Kingdom: The Far Reaches (82), Pebble Beach Golf Links (88), Return Fire (78), Shock Wave (84), Shock Wave: Operation JumpGate (76), The Horde (79) |
| 50 bis 74 % | **13**: Abadia Extensum\* (74), BladeForce (54), Dead Money\* (74), Olympic Games (64), OverDrivin' (58), PaTaank (59), Road Race (53), Road Rash (67), Scramble Cobra (60), Space Hulk (67), Star Fighter (55), Total Eclipse (55), Way of the Warrior (53) |
| unter 50 % | **3**: Color Echo (25), Crystal Borg in Hyperspace\* (34), Shadow: War of Succession (49) |

Die übrigen 17 sind auf den Discs nur Filme, Vorschauen oder Programme, und keine Probe für das Spiel selbst: 3D Atlas, Batman, Casper, D, ESPN Golf, Hakone Tower, Myst, NBA-Basketball, Photo Quiz, Policenauts Pilot Disk, Shock Wave 2, Slam 'n Jam, Slopestyle, Striker: World Cup Special, Waialae Country Club Golf, Waterworld, ein Zeichentrickprogramm. Bis auf ESPN Golf (80)
laufen sie voll.

Unter 100 % läuft das Spiel langsamer, und der Ton hat Lücken. Ist die Konsole knapp dran, lässt sie erst Bilder aus, höchstens drei nacheinander.

Das geht nicht:

- **Orion Off-Road:** bricht mit Speichermangel ab, im Original von Opera auch
- **Sword & Sorcery** und die japanische Fassung von **Alone in the Dark**: brauchen das Zeichen-ROM japanischer Konsolen, das hier fehlt
- **Road Rash / Need for Speed** auf dem deutschen Sampler: bleibt schwarz. Die Demo von Road Rash auf einer anderen Disc läuft
- **Gex** auf einer Werbe-Disc von Panasonic: bleibt schwarz, in Opera auch. Von einer anderen Disc läuft es

Auf einer echten Konsole ist **nichts** davon getestet. Flycast bildet Cache und Speicher nicht genau nach, eine echte Dreamcast kann langsamer
sein. Den Klang hat noch niemand mit den Ohren geprüft.

## Technik

| Teil | Lösung |
|---|---|
| ARM60 | Recompiler nach SH-4 (`sys/arm_jit.c`), Seltenes übernimmt der Interpreter von Opera |
| DSP | eigener Recompiler (`sys/dsp_jit.h`). Zahlen und Sprünge, die das System im laufenden Programm ändert, liest der übersetzte Code nach |
| Cel-Engine | `sys/cel.h` und Assembler in `sys/cel_loops.h`: getrennte Wege für gerade, skalierte, gedrehte und frei verzerrte Cels. Farben und Mischungen kommen aus Tabellen. Gleiche Pixelformen werden nur einmal berechnet |
| Zeit | mehrere Zeilen werden zusammen gerechnet, Timer und Unterbrechungen bleiben genau (`sys/machine.c`). Wartende Programme überspringen die Zeit |
| Bild | der PowerVR zeigt das fertige Bild (`sys/video.c`). Kommt die Konsole nicht nach, fallen Bilder weg. Gezeichnet werden sie nur dann nicht, wenn feststeht, dass das Programm jedes Bild ganz neu malt |
| Ton | zwei Stimmen des AICA spielen einen Ring (`sys/sound.c`) |
| Disc | eigene Discs des Creators oder eine echte 3DO-CD (`sys/drive.c`; die CD ist ungetestet) |

## Bauen und prüfen

```sh
source $KOS_BASE/environ.sh
make -C threedo                     # build/threedo/threedo.elf
make -C threedo creator             # Programm und Bootsektor für den Creator
make -C threedo/host test           # Zufallsprogramme: Cels gegen Opera, beide Recompiler gegen die Interpreter; braucht qemu-sh4
threedo/tests/measure.sh ARBEITSORDNER NAME 45 DISC...      # Tempo in Flycast
python -m pytest tools/gdicreator/tests/test_threedo.py
```

`threedo/host/refhost.c` lässt dieselbe Maschine auf dem PC laufen und schreibt Bilder und Ton. `STATS=1`, `KEYS=`, `PADS=`, `SWAP=` und `PROFILE=`
stehen in `sys/main.c`.

## Herkunft und Lizenz

Der Port ist von Pascal Papara und benutzt Teile von **FreeDO** und **Opera**:

- FreeDO: Alexander Troosh, Maxim Grishin, Allen Wright, John Sammons, Felix Lazarev
- Opera: Antonio SJ Musumeci (trapexit) und Mitwirkende, https://github.com/libretro/opera-libretro
- opera-boot: Antonio SJ Musumeci, GPL 2.0, eine eigene Datei (`BOOT.ROM`), Quelltext in [opera-boot](opera-boot)

Die Lizenz von FreeDO ist eine geänderte LGPL. Sie erlaubt **nur nicht kommerzielle Nutzung** und verlangt, alle Beteiligten zu nennen. Beide
Texte liegen auf jeder Disc des Creators.
