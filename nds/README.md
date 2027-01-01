# Nintendo DS auf der Dreamcast

Ein Emulator, der Spiele des Nintendo DS auf der Dreamcast startet. Er braucht **weder BIOS noch Firmware**. Aus deinen Spielen macht der
[Creator](../tools/gdicreator/README.md#nintendo-ds-1) eine Dreamcast-Disc. Spiele liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py SPIEL.nds --nds ZIEL --gdi     # ein Spiel
python tools/gdicreator/gdicreator.py ORDNER --nds ZIEL --cdi        # viele, die Disc beginnt mit einer Liste
```

Gib nur Discs mit Spielen weiter, die du weitergeben darfst. Das Projekt hat nichts mit Nintendo zu tun.

## Bedienung

| Dreamcast | Nintendo DS |
|---|---|
| A, B, X, Y | A, B, X, Y; im Menü umstellbar: so, wie sie am DS liegen |
| Steuerkreuz | Steuerkreuz |
| Stick | Stift, oder im Menü umgestellt das Steuerkreuz |
| R | Stift aufsetzen, solange er zu sehen ist, sonst R |
| L | L |
| Start, L + Start | Start, Select |
| Maus | Stift, links setzt ihn auf, rechts ist A |

**L + R + Start** öffnet das Menü: Bildschirme, Bild weich oder in scharfen Punkten, Tasten, Stick, zurück zur Liste. **L + R + X** wechselt gleich
zur nächsten Anordnung: übereinander, nebeneinander, oberer groß, unterer groß, nur einer von beiden. Texte auf Deutsch oder Englisch, je nach
Sprache der Konsole.

Was Spiele in ihrer Karte sichern, landet auf der Memory Card. Spielstände an beliebiger Stelle gibt es nicht.

## Technik

| Teil | Lösung |
|---|---|
| ARM9 und ARM7 | Recompiler nach SH-4 (`sys/jit.c`, `sys/jit_asm.S`). Die MMU legt den Speicher des DS an seine eigenen Adressen, ein Zugriff kostet keine Prüfung. Register der Programme bleiben in Registern des SH-4. Geräte haben keine Seite: Der erste Zugriff löst eine Ausnahme aus und wird zu einem Aufruf umgeschrieben |
| Warten | Schleifen, die nur warten, werden übersprungen, auch wenn sie durch viele Funktionen gehen: `sys/nds.c` verfolgt ab und zu eine Runde und lässt den Prozessor ruhen, wenn danach alles ist wie vorher |
| Leere Interrupts | Manche Spiele wecken am Ende jeder Bildzeile einen Prozess, der gleich wieder einschläft. `sys/quiet.c` verfolgt das einmal Schritt für Schritt und merkt sich, wovon es abhängt. Solange sich daran nichts ändert, entfällt der Interrupt |
| Bausteine der Spiele | Was die Bibliothek von Nintendo in fast jedem Spiel gleich mitbringt, ersetzt eigener Code: Prozesse wechseln, Interrupts verteilen, teilen, von der Karte lesen (`sys/hle.c`). Erkannt wird es Wort für Wort, alles andere übersetzt der Recompiler |
| BIOS | nachgebaut (`sys/bios.c`): kopieren, entpacken, teilen, warten |
| 2D | Eine ganze Ebene wird eine Textur des PowerVR, neu gemacht werden nur geänderte Kacheln; jedes Sprite wird eine Textur (`sys/gpu.c`). Die vier Paletten des DS sind genau die 1024 Farben im Palettenspeicher des PowerVR: Farbwechsel kosten nichts |
| 3D | Die Befehle der Geometrie rechnet die FPU des SH-4, die Ecken gehen so, wie sie sind, an den PowerVR (`sys/gx.c`). Von Szenen, die ohnehin ausgelassen werden, rechnet er nur die Matrizen. Nimmt ein Spiel jedes Bild als Textur auf, entfallen auch die Aufnahmen, die niemand sieht |
| Ton | Jede der 16 Stimmen ist eine Stimme des AICA, der SH-4 stellt sie selbst ein: kein Mischen, kein Treiber (`sys/sound.c`) |
| Karte | wird in Stücken von 32 KB von der Disc geladen |

Ist die Konsole zu langsam, lässt sie Bilder aus. Reicht das nicht, läuft das Spiel in Zeitlupe.

## Stand

Gemessen in Flycast, je Programm die ersten 35 Sekunden, im Durchschnitt samt Start und Laden. Geprüft mit 72 Spielen aus dem Handel und 18 freien
Programmen: **Alle starten, keines stürzt ab oder bleibt hängen.**

| Tempo | Spiele | freie Programme |
|---|---|---|
| voll, mit ausgelassenen Bildern | 46 | 11 |
| zwei Drittel und mehr | 17 | 2 |
| 40 % und mehr | 8 | 3 |
| darunter, nicht spielbar | 1 | 2 |

Zwei Spiele zählen mit 65 Sekunden, weil in den ersten 35 fast nur ihr Start liegt. Wie weit ein Spiel in der Zeit kommt, schwankt, und damit der Durchschnitt.

Die meisten freien Programme, die Dateien von einer SD-Karte lesen wollen, melden nur, dass keine da ist.

Auf einer **echten Konsole ist nichts davon getestet**. Flycast rechnet den Cache kaum mit, eine echte Dreamcast kann langsamer sein. Gemessen ist
der Anfang der Spiele bis in die Menüs, mit wenigen festen Tastendrücken; kein Spiel wurde durchgespielt. Den Klang hat noch niemand mit den Ohren geprüft.

Was fehlt: Mosaik, Schattenpolygone, Kantenlinien, ein Bild als Hintergrund der 3D-Szene, WLAN, Mikrofon,
Zubehör im GBA-Schacht, Spiele für den DSi.

## Bauen und prüfen

```sh
source $KOS_BASE/environ.sh
make -C nds                      # build/nds/nds.elf
make -C nds creator              # Programm und Bootsektor für den Creator
make -C nds/tests                # Fassung für den PC, macht Bilder
make -C nds/tests sh4            # dasselbe mit dem Recompiler, für qemu-sh4
build/nds/host SPIEL.nds -n 600 -s 300,600 -o ZIEL -k "120:start 300-360:a 400:t128/96"
qemu-sh4 build/nds/jit-sh4 2000 1          # Zufallsprogramme: Recompiler gegen Interpreter
ASKEW=1 qemu-sh4 build/nds/jit-sh4 2000 1  # dasselbe für Emulatoren ohne Ausnahme bei ungeraden Adressen
python -m pytest tools/gdicreator/tests/test_nds.py
```

`STATS=1` schreibt Zeiten auf die serielle Schnittstelle, `PROFILE=n` misst die Bilder vor Bild n (`tests/profile.py` nennt die Stellen beim Namen),
`KEYS="300:start 500:t128/96"` drückt Tasten und setzt den Stift auf.
