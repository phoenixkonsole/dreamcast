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

**L + R + Start** öffnet das Menü: Disc wechseln, anderes Spiel starten, Spielstand sichern und laden, Tasten, Bild weich oder scharf, 50 oder 60 Hz, Neustart. Texte auf
Deutsch oder Englisch, je nach Sprache der Konsole. Was Spiele im Speicher des 3DO sichern, landet auf der Memory Card in A.

### Spielstände

Im Menü sicherst du das Spiel an jeder Stelle und lädst es später wieder, auch aus einem anderen Spiel derselben Disc heraus. Es gibt drei Plätze. Ein
Stand ist gepackt 1 bis 2,5 MB groß und damit zu viel für eine Memory Card. Er liegt deshalb im Speicher und ist **weg, wenn du die Konsole
ausschaltest**. Was das Spiel selbst sichert, bleibt auf der Memory Card, auch wenn du einen älteren Stand lädst.

### Discwechsel

- **Im Menü:** „Disc wechseln“ legt eine andere Disc aus der Liste ein, das Spiel läuft dabei weiter. Das ist für Spiele mit mehreren Discs
  gedacht. „Anderes Spiel starten“ beginnt von vorn.
- **Am Deckel:** Disc tauschen und zumachen. Danach fragt der Emulator, ob das Spiel mit der neuen Disc weitergehen oder die Disc starten soll.

Wechsle dann, wenn das Spiel danach fragt. Wer während eines Films oder beim Laden wechselt, bekommt Lesefehler, wie am echten 3DO.
Geprüft mit Sampler-Discs: Nach dem Wechsel lädt das Programm von der neuen Disc genauso viel wie ohne Wechsel. Ein Spiel mit zwei Discs stand zum
Testen nicht zur Verfügung, und den Deckel kann Flycast hier nicht nachstellen.

## Stand

Gemessen in Flycast an 109 Titeln: freie Homebrew (\*) und offizielle Demo- und Sampler-Discs, je 20 bis 45 Sekunden Rechenzeit ab einer Stelle im
Spiel oder in seiner Demo. Volles Tempo heißt: 60 (PAL: 50) Halbbilder des 3DO in jeder Sekunde, Spiel und Ton laufen also so schnell wie am
Original. Als voll zählen 97 % und mehr im Mittel. Die Zahlen gelten nur für die gemessene Stelle, ganze Spiele hat niemand durchgespielt.

86 davon sind Spiele. **85 laufen mit vollem Tempo,** 29 davon mit Hilfe:

| | Spiele |
|---|---|
| volles Tempo | **56**: 3DO Breakout\*, Alone in the Dark, Astropatank\*, AutoBahn Tokio, BattleSport, Biofury\*, Bizarro Untergrund\*, Chiki Chiki Machine Mou Race 2, Color Echo, Crystal Borg in Hyperspace\*, Dead Money\*, Dragon's Lair, Evil Australians\*, Flopon World, Gex, Gridders, Heli Copt3rs\*, HouseKeeper, Icebreaker, Jingles Defense\*, KillMinds\*, Lycanthropy\*, MegaRace, Montana Jones, Noggin Knockers 2\*, Noggin Knockers\*, Phoenix 3, Pinball, PO'ed, Pretty Soldier Sailor Moon S, Pro Yakyuu Virtual Stadium, Puzzle Bobble, Real 3DO Tetris 1\*, Real 3DO Tetris 2\*, Road Race, Road Rash, Scramble Cobra, Shadow: War of Succession, Shanghai, Sotsugyou: Graduation, Space Ace, Space Cadet Pinball\*, Space II\*, Starblade, Stellar 7: Draxon's Revenge, Sword & Sorcery, T&E VR Golf: Masters, Theme Park, Trip'd, V-Goal Soccer '96, Vector Vigil\*, Warp World, WD\*, Wolfenstein 3D, Yu Yu Hakusho, Yuujou Densetsu: The Doraemons |
| volles Tempo, mit weniger Takt (Prozent) | **29**: Abadia Extensum\* (65), Alone in the Dark (Japan) (77), Alone in the Dark 2 (84), Ballz (80), BladeForce (72), Captain Quazar (96), Cyberia (76), Flying Nightmares (59), Kingdom: The Far Reaches (76), Megadas (94), Olympic Games (65), Orion Off-Road (84), Out of This World (64), OverDrivin' (92), PaTaank (94), Perfect World (90), Return Fire (95), Sewer Shark (77), Shock Wave (76), Shock Wave: Operation JumpGate (85), Soccer Kid (87), Space Hulk (84), Star Control II (93), Star Fighter (76), Super Street Fighter II X (90), Syndicate (97), The Horde (90), Total Eclipse (75), Way of the Warrior (60) |
| langsamer (Tempo in Prozent) | **1**: Pebble Beach Golf Links (93) |

**Weniger Takt** heißt: Reicht die Dreamcast nicht, bekommt der Prozessor des 3DO automatisch weniger zu tun, im Mittel so viel wie in der
Klammer, mindestens 60 %. Spiel und Ton behalten ihr Tempo, aber das Spiel macht weniger Bilder in der Sekunde und ruckelt mehr als am
Original. Am meisten trifft das BladeForce, Flying Nightmares und Way of the Warrior mit rund 20 Bildern in der Sekunde. Wird Luft frei, steigt der Takt wieder.
Bei einem Szenenwechsel kann das Tempo trotzdem für ein, zwei Sekunden einbrechen, und der Ton hat dann Lücken.

Die übrigen 23 sind auf den Discs nur Filme, Vorschauen oder Programme, und keine Probe für das Spiel selbst: 3D Atlas, 3DO Magazine, 3DO Soft News, Batman, Casper, D, ein Zeichentrickprogramm, ESPN Golf (93), Flugsimulator, Hakone Tower, Harrier, Myst, NBA-Basketball, Photo Quiz, Policenauts Pilot Disk, Shock Wave 2, Slam 'n Jam, Slopestyle, Striker: World Cup Special, The Daedalus Encounter, Vorspann von Road Rash, Waialae Country Club Golf, Waterworld (91).
Bis auf die mit Zahl laufen sie voll.

Fünf Titel, die anfangs nicht liefen, tun es jetzt: Orion Off-Road, Sword & Sorcery, das japanische Alone in the Dark, Road Rash vom deutschen Sampler und
Gex von einer Werbe-Disc.

Auf einer echten Konsole ist **nichts** davon getestet. Flycast bildet Cache und Speicher nicht genau nach und rechnet nicht mit, wie lange der
PowerVR selbst zum Zeichnen braucht. Eine echte Dreamcast kann langsamer sein. In Flycast war für die Messung eine kleine Korrektur nötig: Bilder,
die der PowerVR in eine Textur zeichnet, mischt er dort jetzt mit 8 Bit je Farbe wie das Original. Den Klang hat noch niemand mit den Ohren geprüft.

## Technik

| Teil | Lösung |
|---|---|
| ARM60 | Recompiler nach SH-4 (`sys/arm_jit.c`), Seltenes übernimmt der Interpreter von Opera |
| DSP | eigener Recompiler (`sys/dsp_jit.h`). Zahlen und Sprünge, die das System im laufenden Programm ändert, liest der übersetzte Code nach |
| Cel-Engine | Der PowerVR zeichnet die Cels als Polygone in eine Textur (`sys/gpu.c`, `sys/cel_gpu.h`), mit Mischung, Farbverlauf und Verzerrung. Liest ein Programm das Bild aus dem Speicher oder will etwas, das er nicht kann, übernimmt die CPU |
| Cels in der CPU | `sys/cel.h` und Assembler in `sys/cel_loops.h`: getrennte Wege für gerade, skalierte, gedrehte und frei verzerrte Cels. Farben und Mischungen kommen aus Tabellen |
| Zeit | mehrere Zeilen werden zusammen gerechnet, Timer und Unterbrechungen bleiben genau (`sys/machine.c`). Wartende Programme überspringen die Zeit |
| Tempo | Kommt die Konsole länger nicht nach, sinkt der Takt des ARM schrittweise bis auf 60 % (`sys/main.c`) |
| Bild | der PowerVR zeigt das fertige Bild (`sys/video.c`). Kommt die Konsole nicht nach, fallen Bilder weg. Gezeichnet werden sie nur dann nicht, wenn feststeht, dass das Programm jedes Bild ganz neu malt |
| Ton | zwei Stimmen des AICA spielen einen Ring (`sys/sound.c`) |
| Schrift | Japanische Programme finden ihre Schriftzeichen in `KANJI.ROM`. Die Zeichen sind aus der freien Schrift Shinonome (`tools/kanji.py`) |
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
- Shinonome: gemeinfreie Schrift, https://openlab.ring.gr.jp/efont/shinonome/, daraus `KANJI.ROM`
- opera-boot: Antonio SJ Musumeci, GPL 2.0, eine eigene Datei (`BOOT.ROM`), Quelltext in [opera-boot](opera-boot)

Die Lizenz von FreeDO ist eine geänderte LGPL. Sie erlaubt **nur nicht kommerzielle Nutzung** und verlangt, alle Beteiligten zu nennen. Beide
Texte liegen auf jeder Disc des Creators.
