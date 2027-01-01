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

Gemessen in Flycast an 109 Titeln: freie Homebrew (\*) und offizielle Demo- und Sampler-Discs, je 30 Sekunden Rechenzeit ab einer Stelle im
Spiel oder in seiner Demo. Volles Tempo heißt: 60 (PAL: 50) Halbbilder des 3DO in jeder Sekunde, Spiel und Ton laufen also so schnell wie am
Original. Als voll zählen 97 % und mehr im Mittel. Die Zahlen gelten nur für die gemessene Stelle, ganze Spiele hat niemand durchgespielt.

**Alle 82 Spiele, die im Spiel selbst gemessen sind, laufen mit vollem Tempo,** 37 davon mit Hilfe:

| | Spiele |
|---|---|
| volles Tempo | **45**: 3DO Breakout\*, Abadia Extensum\*, Astropatank\*, AutoBahn Tokio, BattleSport, Biofury\*, Captain Quazar, Crystal Borg in Hyperspace\*, Dead Money\*, Evil Australians\*, Flopon World, Gex, Gridders, Heli Copt3rs\*, HouseKeeper, Jingles Defense\*, KillMinds\*, Lycanthropy\*, MegaRace, Noggin Knockers 2\*, Noggin Knockers\*, Pebble Beach Golf Links, Phoenix 3, PO'ed, Puzzle Bobble, Real 3DO Tetris 1\*, Real 3DO Tetris 2\*, Road Race, Scramble Cobra, Shanghai, Sotsugyou: Graduation, Space Ace, Space Cadet Pinball\*, Space II\*, Star Control II, Starblade, Sword & Sorcery, T&E VR Golf: Masters, Theme Park, Trip'd, V-Goal Soccer '96, Vector Vigil\*, WD\*, Wolfenstein 3D, Yuujou Densetsu: The Doraemons |
| volles Tempo, mit weniger Takt (Prozent) | **37**: Alone in the Dark (77), Alone in the Dark (Japan) (78), Alone in the Dark 2 (88), Ballz (76), Bizarro Untergrund\* (77), BladeForce (64), Cyberia (83), Dragon's Lair (94), Flying Nightmares (59), Icebreaker (97), Kingdom: The Far Reaches (77), Megadas (87), Olympic Games (65), Orion Off-Road (78), Out of This World (75), OverDrivin' (93), PaTaank (85), Perfect World (85), Pinball (90), Pretty Soldier Sailor Moon S (80), Pro Yakyuu Virtual Stadium (97), Return Fire (89), Road Rash (93), Sewer Shark (80), Shadow: War of Succession (92), Shock Wave (92), Shock Wave: Operation JumpGate (85), Soccer Kid (91), Space Hulk (93), Star Fighter (94), Stellar 7: Draxon's Revenge (84), Super Street Fighter II X (94), Syndicate (97), The Horde (89), Total Eclipse (69), Way of the Warrior (70), Yu Yu Hakusho (87) |

**Weniger Takt** heißt: Reicht die Dreamcast nicht, bekommt der Prozessor des 3DO automatisch weniger zu tun, im Mittel so viel wie in der
Klammer, mindestens 60 %. Spiel und Ton behalten ihr Tempo, aber das Spiel macht weniger Bilder in der Sekunde und kann mehr ruckeln als am
Original. Wird Luft frei, steigt der Takt wieder. Bei einem Szenenwechsel kann das Tempo trotzdem für ein, zwei Sekunden einbrechen, am meisten bei
Ballz (72 %) und Noggin Knockers 2 (82 %). Der Ton hat dann Lücken.

Nur im Menü oder Vorspann gemessen sind Chiki Chiki Machine Mou Race 2, Montana Jones, Warp World. Weitere 24 Titel sind auf den Discs nur Filme, Vorschauen oder
Programme: 3D Atlas, 3DO Magazine, 3DO Soft News, Batman, Casper, Color Echo, D, ein Zeichentrickprogramm, ESPN Golf, Flugsimulator, Hakone Tower, Harrier, Myst, NBA-Basketball, Photo Quiz, Policenauts Pilot Disk, Shock Wave 2, Slam 'n Jam, Slopestyle, Striker: World Cup Special, The Daedalus Encounter, Vorspann von Road Rash, Waialae Country Club Golf, Waterworld. Auch sie laufen voll, sagen aber nichts über das Spiel selbst.

Fünf Titel, die anfangs nicht liefen, tun es jetzt: Orion Off-Road, Sword & Sorcery, das japanische Alone in the Dark, Road Rash vom deutschen Sampler und
Gex von einer Werbe-Disc.

Auf einer echten Konsole ist **nichts** davon getestet. Flycast bildet Cache und Speicher nicht genau nach und rechnet nicht mit, wie lange der
PowerVR selbst zum Zeichnen braucht. Eine echte Dreamcast kann langsamer sein. In Flycast war für die Messung eine kleine Korrektur nötig: Bilder,
die der PowerVR in eine Textur zeichnet, mischt er dort jetzt mit 8 Bit je Farbe wie das Original. Den Klang hat noch niemand mit den Ohren geprüft.

Die Bilder aller gemessenen Spiele sind mit denen der PC-Version verglichen (gleicher Kern, aber ohne Recompiler und PowerVR). Dabei fielen
Fehler auf, die das Tempo nicht zeigt: ein fehlendes Motorrad in Road Rash, stehendes Wasser in The Horde, Flackern in PAL-Spielen. Sie sind behoben.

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
- opera-boot: Antonio SJ Musumeci, GPL 2.0, eine eigene Datei (`BOOT.ROM`), Quelltext in [opera-boot](opera-boot). Geändert: Das 3DO-Logo im Startbild ist entfernt (`tools/plain_boot.py`)

Die Lizenz von FreeDO ist eine geänderte LGPL. Sie erlaubt **nur nicht kommerzielle Nutzung** und verlangt, alle Beteiligten zu nennen. Beide
Texte liegen auf jeder Disc des Creators.
