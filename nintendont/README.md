# Nintendon't: Nintendo 64 auf der Dreamcast

Ein Emulator, der Programme für den Nintendo 64 auf der Dreamcast startet, gedacht für Homebrew. Er braucht **kein BIOS**. Aus deinen
ROMs macht der [Creator](../tools/gdicreator/README.md#nintendont-1) eine Dreamcast-Disc. ROMs liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py SPIEL.z64 --nintendont ZIEL --gdi     # eine ROM
python tools/gdicreator/gdicreator.py ORDNER --nintendont ZIEL --cdi        # viele, die Disc beginnt mit einer Liste
```

Lesbar sind `.z64`, `.n64` und `.v64`, einzeln, in ZIP-Dateien oder in Ordnern. In der Oberfläche heißt der Punkt „Nintendon't“. Gib nur Discs
mit ROMs weiter, die du weitergeben darfst.

Das Projekt hat nichts mit Nintendo zu tun, und auch nichts mit dem gleichnamigen Programm für Wii und Wii U.

## Bedienung

| Dreamcast | A und X (Vorgabe) | A und B | Z auf X |
|---|---|---|---|
| A | A | A | A |
| B | C unten | B | B |
| X | B | C links | Z |
| Y | C links | C oben | C rechts |
| L | Z | Z | L |
| R | R | R | R |

Start ist Start, der Stick ist der Stick. Das Steuerkreuz ist das Steuerkreuz oder, im Menü umgestellt, die vier C-Tasten. Bis zu vier
Controller.

Bis zu **vier Spieler**: Jeder Anschluss der Dreamcast ist einer am N64. Steckt in A nichts, spielt der erste Controller, der da ist, an seiner
Stelle. Liste und Menü lassen sich mit jedem bedienen. Das
Controller Pak steckt immer nur beim ersten.

**L + R + Start** öffnet das Menü: Tasten, Steuerkreuz, Texturen weich oder in scharfen Punkten, Controller Pak, zurück zur Liste. Texte auf Deutsch oder Englisch, je nach Sprache
der Konsole.

Was Spiele im Modul sichern (EEPROM, SRAM, FlashRAM) und das Controller Pak landen auf der Memory Card, etwa drei Sekunden nach dem letzten
Schreiben. Spielstände an beliebiger Stelle gibt es nicht.

## Technik

| Teil | Lösung |
|---|---|
| R4300 | Recompiler nach SH-4 (`sys/jit.c`, `sys/jit_asm.S`). Die MMU legt den Speicher des N64 in festem Abstand zu seinen eigenen Adressen ab, ein Zugriff kostet keine Prüfung. Register werden mit 32 Bit geführt, solange kein Programm 64 braucht. Warteschleifen werden übersprungen. Kurze Sprünge nach vorn bleiben im selben Block, die Register behalten dabei ihren Platz. Auch Programme in Speicher, den das Spiel über den TLB einblendet, werden übersetzt; dort fragt ein Block einmal je Register, ob es auf uneingeblendeten Speicher zeigt |
| RSP, Grafik | die üblichen Programme Fast3D, F3DEX und F3DEX2 sind nachgebaut, dazu eine Abwandlung von Fast3D mit eigenen Dreieckslisten und ein ganz eigenes Programm für Landschaften (`sys/gfx.c`) |
| RSP, Ton | die üblichen Tonprogramme sind nachgebaut: das der Entwicklungswerkzeuge in drei Fassungen, dessen neuere Fassung und zwei von Nintendo von 1996 und 1998; auf der Dreamcast mit Gleitkommazahlen (`sys/alistf.c`, Schleifen in `sys/alistf_asm.S`), zum Vergleich auch genau (`sys/alist.c`). Der Unterschied liegt bei etwa −42 bis −53 dB |
| RSP, alles andere | Recompiler nach SH-4 (`sys/rspjit.c`). Den Interpreter (`sys/rsp.c`) gibt es noch für den PC und zum Vergleich |
| RDP | wird zu Polygonen für den PowerVR (`sys/rdp.c`, `sys/video.c`). Texturen werden mit ihren Farbformeln umgerechnet und aufgehoben, bekannte werden gar nicht erst in den Texturspeicher kopiert. Bilder, die ein Programm erst zeichnet und dann als Textur benutzt, zeichnet der PowerVR in eine Textur; Fotos und Filme in YUV gehen auch |
| Bilder, die das Programm selbst malt | werden erkannt und als Textur gezeigt |
| Ton | zwei Stimmen des AICA spielen einen Ring (`sys/sound.c`) |
| Modul | ROMs bis etwa 5,5 MB liegen ganz im Speicher, größere werden stückweise von der Disc geladen |

Ist die Konsole zu langsam, lässt sie Bilder aus, höchstens zwei nacheinander, und bei Spielen mit wenigen Bildern keine.
Reicht das nicht, bekommt das Spiel einen langsameren Prozessor: Zeit und Ton laufen weiter, es berechnet aber weniger Bilder.
Das hilft nur Spielen, die sich nach der Uhr richten. Viele andere gehen mit jedem berechneten Bild einen festen Schritt weiter und wären
dann in Zeitlupe, obwohl der Takt der Bildausgabe stimmt. Werden die berechneten Bilder weniger, wird die Bremse deshalb wieder gelöst,
außer das Spiel liegt ohne sie unter 85 %. Große Spiele zeigen oft nur 6 bis 15 Bilder in der Sekunde.
Kommt sie länger nicht nach, werden außerdem die Stimmen mit halber Abtastrate gerechnet; die Höhen klingen dann weicher.

## Stand

Gemessen in Flycast, je 15 Sekunden vom Start an, mit 189 Homebrew-ROMs:

| Tempo | ROMs |
|---|---|
| voll | 142, drei davon PAL mit 50 Bildern |
| mindestens zwei Drittel | 17 |
| mindestens die Hälfte | 14 |
| langsamer | 9 |
| kein Messwert | 7: drei bleiben am Anfang stehen, vier kommen in dieser Zeit nicht auf 60 Bilder |

Das Tempo ist hier der Takt der Bildausgabe. Ob ein Spiel dabei auch alle seine Bilder berechnet, zeigt erst `made` bei `STATS=1`, verglichen
mit `host -g` auf dem PC. Für die 189 ROMs ist das nicht nachgemessen, und die Tabelle stammt von einer früheren Fassung.

Auf einer echten Konsole ist nichts davon getestet. Flycast rechnet den Cache kaum mit, eine echte Dreamcast kann also langsamer sein. Unter
100 % Tempo hat der Ton Lücken. Den Klang hat noch niemand mit den Ohren geprüft.

## Bauen und prüfen

```sh
source $KOS_BASE/environ.sh
make -C nintendont                  # build/nintendont/nintendont.elf
make -C nintendont creator          # Programm und Bootsektor für den Creator
make -C nintendont/tests            # Fassung für den PC, macht Bilder
make -C nintendont/tests sh4        # dasselbe mit dem Recompiler, für qemu-sh4
build/nintendont/host SPIEL.z64 -n 600 -s 300,600 -o ZIEL -k "120:start 300-360:a"
build/nintendont/host SPIEL.z64 -n 600 -a        # nachgebauter Ton gegen den Interpreter des RSP
qemu-sh4 build/nintendont/jit-sh4 1 2000         # Zufallsprogramme: Recompiler gegen Interpreter
qemu-sh4 build/nintendont/rsp-sh4 1 2000         # dasselbe für den RSP
python -m pytest tools/gdicreator/tests/test_nintendont.py
```

`STATS=1` schreibt Zeiten auf die serielle Schnittstelle, `PROFILE=n` misst die letzten Bilder vor Bild n, `KEYS="300:start 500:a"` drückt Tasten.
