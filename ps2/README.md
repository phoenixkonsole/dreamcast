# PS2 auf der Dreamcast

Ein Emulator, der Programme für die PlayStation 2 auf der Dreamcast startet, gedacht für kleine Homebrew und Demos. Er braucht **kein BIOS**:
Was Programme vom Betriebssystem und vom zweiten Prozessor erwarten, ist neu geschrieben. Aus deinen Programmen macht der
[Creator](../tools/gdicreator/README.md#playstation-2-1) eine Dreamcast-Disc. Programme und Spiele liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py PROGRAMM.elf --ps2 ZIEL --gdi     # eines
python tools/gdicreator/gdicreator.py ORDNER --ps2 ZIEL --cdi           # viele, die Disc beginnt mit einer Liste
```

Lesbar sind `.elf`, `.zip` und `.iso` (bis 9 GB; was nach dem Kürzen übrig bleibt, muss auf eine GD-ROM passen), einzeln oder in Ordnern. Dateien neben einem Programm kommen mit. In der Oberfläche heißt
der Punkt „PlayStation 2“. Gib nur Discs mit Programmen weiter, die du weitergeben darfst.

### Filme auf Spiele-Discs

Filme machen oft den größten Teil einer Disc aus. `--films` sagt, was mit denen von Sony (`.pss`) und Electronic Arts (`.mpc`) geschieht, in der Oberfläche
ist es eine Auswahl:

| Wert | Was geschieht |
|---|---|
| `own` (Vorgabe) | Der Emulator spielt sie selbst, mit eigenem Player in vollem Tempo. Start oder A überspringt. Haben sie keinen Platz, werden sie gekürzt |
| `short` | Sie fallen weg, das Spiel macht sofort weiter. Auch leere Stellen werden nicht gespeichert |
| `original` | Das Image bleibt, wie es ist. Das Spiel dekodiert seine Filme selbst, mit etwa 2 Bildern je Sekunde |

Damit wurde aus 565 MB (PBPX-95205) 197 MB, aus 1270 MB (Smash Court) 329 MB und aus 477 MB (Sega) 202 MB. Die Nummern aller Sektoren bleiben, denn viele Spiele kennen sie
auswendig. Filme in Archiven des Spiels (WipEout Fusion) und andere Formate (Bink) werden nicht erkannt.

Das Projekt hat nichts mit Sony zu tun.

## Was zu erwarten ist

**Spiele aus dem Laden laufen nicht.** Die PS2 hat 32 MB Speicher, zwei Vektoreinheiten und etwa das Zehnfache an Rechenleistung; die Dreamcast hat
16 MB und einen Prozessor mit 200 MHz. Kleine Programme aus der Homebrew-Szene laufen, manche davon in vollem Tempo. Programme mit viel 3D laufen
langsam oder gar nicht.

## Bedienung

| Dreamcast | PS2 |
|---|---|
| A, B, X, Y | Kreuz, Kreis, Quadrat, Dreieck |
| Steuerkreuz, Stick | Steuerkreuz, linker Stick |
| L, R | L1, R1 (im Menü umstellbar: L2, R2 oder beide) |
| Start | Start |
| L + Start | Select |

**L + R + Start** öffnet das Menü: Schultertasten, Texturen weich oder in scharfen Punkten, zurück zur Liste. Texte auf Deutsch oder Englisch, je
nach Sprache der Konsole. Was Programme auf ihre Memory Card schreiben, landet auf der der Dreamcast, soweit es dort Platz hat.

Läuft ein Programm langsam, fragt es auch die Tasten selten ab. Dann hilft es, sie länger zu halten.

## Technik

| Teil | Lösung |
|---|---|
| Hauptprozessor (EE) | Recompiler nach SH-4 (`sys/jit.c`, `sys/jit_asm.S`). Die MMU legt den Speicher der PS2 an seine eigenen Adressen, ein Zugriff kostet keine Prüfung. Seltene Befehle macht der Interpreter (`sys/ee.c`) |
| Vektoreinheiten (VU0, VU1) | ganze Programme werden nach SH-4 übersetzt (`sys/vujit.c`), was er nicht kann, macht `sys/vu.c` |
| Grafik (GS) | wird zu Polygonen für den PowerVR (`sys/gs.c`, `sys/video.c`). Texturen werden umgerechnet und aufgehoben. Was ein Programm Punkt für Punkt ins Bild schickt, wird zu Texturen |
| Filme (IPU) | MPEG-2 in `sys/ipu.c`, mit allen Befehlen der PS2 |
| Filme, eigener Player | Liest das Spiel den Anfang eines Films, hält der Emulator die PS2 an und spielt ihn selbst (`sys/film.c`, `sys/mpeg.c`), große Filme gleich in halber Größe. Das Spiel bekommt danach nur 16 schwarze Bilder |
| Bekannte Schleifen | Filmschleifen aus Sonys Bibliothek, ein Tonmischer von Electronic Arts und ein Entpacker von Namco sind fertiger SH-4-Code (`sys/native.c`). Erkannt werden sie an ihren Befehlen, nicht am Spiel |
| Ton (SPU2) | Stimmen der PS2 spielt der AICA direkt, Tonströme laufen über einen Ring (`sys/sound.c`) |
| Zweiter Prozessor (IOP) | Die üblichen Module von Sony und aus dem PS2SDK (Dateien, Controller, Memory Card, CD, Ton) sind durch eigenen Code ersetzt (`sys/iop.c`). Module, die Spiele selbst mitbringen, laufen wirklich: Der Recompiler des Hauptprozessors übersetzt auch sie, Threads, Semaphoren und Aufrufe zwischen den Prozessoren macht `sys/iopk.c` |
| Betriebssystem | Threads, Semaphoren, Interrupts, Alarme und der Start weiterer Programme in `sys/kernel.c` |

### Speicher

Für das Programm bleiben etwa 12,3 MB. Jede Seite von 64 KB gibt es erst, wenn das Programm sie anfasst. Ist alles vergeben, wird die Seite gepackt,
die am längsten niemand gebraucht hat, und **im Videospeicher** abgelegt, danach im Speicher des Tonchips. Bei der nächsten Benutzung kommt sie
zurück (`sys/pages.c`, `sys/words.h`, `sys/bytes.h`). Für Texturen bleiben 1200 KB, für Ton 500 KB, und im Notfall ein Drittel und die Hälfte davon. Texturen, die
länger nicht zu sehen waren, machen Platz. So läuft auch ein Testprogramm, das 18 MB am Stück
benutzt.

Spiele füllen ihren Speicher vor allem mit Dateien, die sie danach nur noch lesen. Was noch genau so ist, wie es **von der Disc** kam, braucht keine
Kopie: Es wird weggeworfen und bei Bedarf neu gelesen. Woher jede Stelle stammt und ob sie unverändert ist, weiß `sys/origin.c`. Das geht nur mit
Disc-Images (`.iso`). Wie viel genau hineingeht, hängt davon ab, wie gut sich der Inhalt packen lässt.

## Stand

Alles ist in **Flycast** oder auf dem PC gemessen. **Auf einer echten Konsole ist nichts davon getestet.** Flycast rechnet den Cache kaum mit, eine
echte Dreamcast kann also langsamer sein. Den Klang hat noch niemand mit den Ohren geprüft. „Bilder“ sind die gezeigten je Sekunde.

| Programm | In Flycast |
|---|---|
| PSMS (Master System) | läuft, etwa 60 Bilder |
| NeoPop (Neo Geo Pocket) | läuft bis in seine Auswahl, etwa 50 Bilder |
| PS2 InfoGB (Game Boy) | zeigt sein Titelbild, etwa 46 Bilder |
| Weihnachtsdemo (xmas) | läuft, etwa 14 Bilder |
| Cruisin (Demo von Abyss) | etwa 5 Bilder, in späteren Szenen fehlen Teile |
| VECX, VICE (VIC-20), TempGBA | starten und warten auf ROMs; VICE bleibt dabei schwarz |
| Tennix | lädt etwa eine Minute, dann erscheint das Hauptmenü. Braucht mehr Speicher, als da ist: 83 Seiten wurden ausgelagert |
| Megadentro (Demo) | bleibt nach dem Logo stehen |
| p51 | bleibt schwarz, auch auf dem PC |

### Demo-Discs

Zuerst die Disc PBPX-95205, die der PS2 beilag, und die Demo von Need for Speed: Hot Pursuit 2:

| Programm | Auf dem PC | In Flycast |
|---|---|---|
| Startfilm der Disc | richtig | mit eigenem Player in vollem Tempo, sonst etwa 2 Bilder |
| Menü der Disc | richtig, mit bewegten Filmstreifen | richtig, etwa 3 Bilder. Die Filmstreifen flackern |
| YABASIC, aus dem Menü | startet | startet und zeigt seine Anleitung, 30 Bilder |
| SSX | Logos und Film richtig, weiter als bis zum Film nicht probiert | beide Filme mit eigenem Player in vollem Tempo (1000 Bilder in 40 Sekunden, 2 ausgelassen) |
| FIFA 2001 | bis ins Stadion, Spieler und Rasen zu sehen. Teile von Rasen und Tribüne fehlen zeitweise | Titel und Ladebild, nach etwa fünf Minuten das Stadion (1 Bild), dann reicht der **Speicher nicht** |
| Hot Pursuit 2 | Titel, Menü, Ladebild, Rennen. Im Himmel und in Bäumen sind Löcher | Titel und Ladebilder. Nach neun Minuten lädt es noch |

Danach fünf weitere Discs. Alle starten:

| Programm | Auf dem PC | In Flycast |
|---|---|---|
| Smash Court Tennis Pro Tournament 2 (SCED-52618) | Laden, Logos, Vorspann | Laden und Logos, nach etwa 45 Sekunden |
| Championsheep Rally (SLPS-25001) | Logos, Titel, Menü | das erste Logo (NEKO), weiter in einer Minute nicht |
| WipEout Fusion (SCED-50768) | Filme, Titel, Laden nach Start | bis „Sony Computer Entertainment Europe Presents“, langsam |
| Sega-Disc (SCED-50761): Menü | richtig | nicht geprüft |
| … Ecco the Dolphin | Logos, dann die Seite zur Steuerung vor der Unterwasserszene | Ladebalken, in einer Minute zu drei Vierteln voll |
| … Headhunter | Logos, Titel. In der Auswahl 50/60 Hz und im Titel fehlen Teile der Schrift | Auswahl 50/60 Hz, weiter nicht probiert |
| … Rez | Warnhinweis, weiter nicht geprüft | Warnhinweis, danach schwarz und langsam |
| PBPX-95204 | Hinweistext, Menü | Film mit eigenem Player, dann der Hinweistext |

**Spielbar ist von den Spielen keines.**

Die Filmstreifen flackern, weil das Programm fest mit einem Durchlauf je Bildwechsel rechnet und sie sonst in den falschen der
beiden Bildspeicher schreibt.

SSX, FIFA 2001 und Hot Pursuit 2 bringen eigene Programme für den zweiten Prozessor mit. Die laufen jetzt (`sys/iopk.c`), vorher warteten die Spiele
für immer auf sie. Was sie auf der Dreamcast aufhält, ist der Speicher: FIFA benutzt die 32 MB ganz, und Hot Pursuit 2 sucht beim Laden immer wieder
in Tabellen, die nicht gleichzeitig Platz haben, sodass fast alle Zeit in das Auslagern geht.

### Bekannte Fehler

- Was ein Programm einmal zeichnet und dann stehen lässt, verschwindet manchmal, wenn es danach nur noch kleine Teile des Bildes neu zeichnet
- In den Zufallstests weichen wenige Programme mit Kommazahlen vom Interpreter ab (etwa 1 von 2000), ebenso einzelne der Vektoreinheiten. Bei ganzen Zahlen
  gibt es keine Abweichung
- Bilder in Texturen zu zeichnen geht nur in einfachen Fällen
- Module für den zweiten Prozessor, die selbst auf dessen Hardware zugreifen, laufen nicht
- FISHES (auf derselben Disc) bleibt in einem Programm der VU0 hängen

## Bauen und prüfen

```sh
source $KOS_BASE/environ.sh
make -C ps2                         # build/ps2/ps2.elf
make -C ps2 creator                 # Programm und Bootsektor für den Creator
make -C ps2/tests                   # Fassung für den PC, macht Bilder
make -C ps2/tests sh4               # dasselbe mit dem Recompiler, für qemu-sh4
make -C ps2/tests ipu               # der Filmdecoder der PS2 gegen ffmpeg
make -C ps2/tests mpeg              # der des eigenen Players, FILMS="..." nimmt andere Filme dazu
make -C ps2/tests native            # dann build/ps2/native PROGRAMM...: die Schleifen aus native.c gegen den Interpreter
build/ps2/host PROGRAMM.elf -n 600 -e 100 -o ZIEL -k "120:start 300:x"
build/ps2/host PROGRAMM.elf -r ORDNER -d DISC.iso      # ein Programm von einer entpackten Disc
qemu-sh4 build/ps2/sh4/jit 4000 1                      # Zufallsprogramme: Recompiler gegen Interpreter; f am Ende: mit Kommazahlen
qemu-sh4 -B 0x100000000 build/ps2/sh4/host PROGRAMM.elf  # die PC-Fassung mit dem Recompiler
qemu-sh4 build/ps2/sh4/vu 400 1                        # dasselbe für die Vektoreinheiten
ps2/tests/measure.sh ZIEL NAME SEKUNDEN PROGRAMM...    # baut mit STATS=1 und misst in Flycast; DISC.iso:PFAD startet ein anderes Programm der Disc
python -m pytest tools/gdicreator/tests/test_ps2.py
```

`STATS=1` schreibt Zeiten auf die serielle Schnittstelle, `PROFILE=n` misst die 300 Bilder vor Bild n, `PROFILE=-n` ab
Sekunde n (auswerten mit `ps2/tests/profile.py`), `KEYS="300:start 500:x"` drückt Tasten,
`EXTRA=-DCHECK_PAGES` prüft, ob ausgelagerte Seiten richtig zurückkommen.

## Lizenz

GPL v3 oder neuer. Die Codetabellen für MPEG-2 (`sys/ipu_tab.h`) stammen aus libmpeg2, (c) 2000–2003 Michel Lespinasse, 1999–2000 Aaron Holtzman,
GPL v2 oder neuer.
