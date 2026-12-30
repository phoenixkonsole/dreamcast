# TORCS für Dreamcast

The Open Racing Car Simulator 1.3.7 mit geteiltem Bildschirm für einen bis vier Spieler. Es startet von CD-R.

Aus dem Original stammen die Physik (`simuv2`, SOLID 2.0), die Strecken- und Autodaten, die Rennregeln mit Boxenstopp und die
Fahrer `bt`, `berniw`, `inferno` und `olethros`. Neu für die Konsole sind Grafik (PowerVR2), Menüs, Ton (AICA), Steuerung und
Speicherkarte.

- 36 Strecken: 19 Straßenkurse, 9 Ovale, 8 mit Schotter
- 13 Autos, höchstens acht in einem Rennen, Spieler und Computerfahrer zusammen
- Rennen, Meisterschaft und Training, vier Stufen der Schwierigkeit, Automatik oder Handschaltung, Fahrhilfen an oder aus
- Deutsch und Englisch. Einstellungen, Bestzeiten und die laufende Meisterschaft stehen auf der VMU

## Disc

Am einfachsten mit dem [Creator](../tools/gdicreator/README.md#torcs-1), dort sind alle Daten dabei:

```sh
python tools/gdicreator/gdicreator.py --torcs ZIEL --gdi --cdi
```

## Steuerung

| Taste | |
|---|---|
| Analogstick oder Steuerkreuz links/rechts | lenken |
| R oder A | Gas |
| L oder B | Bremse, im Stand rückwärts |
| X | nach hinten sehen |
| Y | andere Kamera |
| Steuerkreuz oben/unten | schalten (Handschaltung). Bei Automatik: unten schaltet den Begrenzer für die Boxengasse |
| Start | Pause |

Diese Liste steht auch im Spiel, im Hauptmenü und in der Pause unter „Steuerung“. Dort stellt jeder mit links/rechts an seinem
eigenen Controller ein, wie stark er lenkt (1 bis 9, normal ist 5).

In den Menüs wählt das Steuerkreuz oder der Stick, A oder Start bestätigt, B geht zurück; festhalten blättert weiter. Jeder Controller
kann sie bedienen, gleich in welchem Anschluss er steckt.

Unter „Spieler und Autos“ tritt jeder mit A oder Start an seinem eigenen Controller bei und wählt dort Auto, Lackierung, Getriebe und Fahrhilfen.
Wird ein Controller im Rennen abgezogen, hält es an. Wer ihn in einen anderen freien Anschluss steckt, fährt damit weiter, auch in einer
gespeicherten Meisterschaft.

## Meisterschaft

Für einen bis vier Spieler, mit den Strecken, der Reihenfolge und den Punkten des Originals (`champ.xml`: 10, 8, 6, 5, 4, 3, 2, 1).
Von den 17 Strecken fehlen Corkscrew und Brondehach, deren Lizenz nicht frei ist. Einstellbar sind 1 bis 15 Rennen, Runden, Gegner,
Können und ob es eine Qualifikation gibt. Anders als im Original:

- In der Qualifikation fahren alle zugleich drei Runden, nicht einer nach dem anderen. Die beste Runde bestimmt den Startplatz.
- Das Rennen endet, sobald alle Spieler im Ziel oder ausgeschieden sind. Für die übrigen zählt der Platz, den sie dann haben.
- Die Länge steht in Runden, nicht in Kilometern (im Original 180 km).

Wer mitten im Rennen aufhört, fährt es später neu. Nach jedem Lauf wird gespeichert.

## Stand

Getestet nur im Emulator Flycast, noch nicht auf einer Dreamcast. Alle Strecken wurden dort geladen und angefahren.
Zahlen aus Flycast; echte Hardware kann langsamer sein:

| | Bilder je Sekunde |
|---|---|
| 1 Spieler, 5 bis 7 Gegner | 46 bis 60, meist 55 bis 60; Ruudskogen 29 bis 45 |
| 2 Spieler, 4 bis 6 Gegner | 37 bis 53; Forza etwa 25 |
| 3 Spieler, 5 Gegner | 34 bis 41 |
| 4 Spieler, bis 4 Gegner | 31 bis 42; Ruudskogen, Alpine 2 und Forza 22 bis 34 |

Das Laden eines Rennens dauert meist 2 bis 6 Sekunden, auf langen Strecken bis 13.

Damit das auf dem SH4 geht, ist einiges anders als auf dem PC:

- Autos haben vier Formen, Strecken zwei. Was am Ende der Sichtweite liegt, wird Ecke für Ecke durchsichtig, statt plötzlich zu erscheinen;
  die Sichtweite richtet sich danach, wie lange ein Bild dauert.
- Die Physik rechnet je nach Zahl der Autos in Schritten von 2 bis 4 ms statt immer 2 ms.
- `berniw` und `inferno` rechnen mit `float` statt `double`. Sie und `olethros` suchen die Ideallinie mit weniger Durchgängen und
  fahren auf manchen Strecken etwas langsamer.
- Die Fahrer merken sich nichts von Rennen zu Rennen.
- Auf „Spring“ (22 km) fahren nur `bt` und `olethros`, die Daten der anderen passen dort nicht in den Speicher.
- Wird die Zeit knapp, zeichnet das Programm die Umgebung weniger weit.

Wiederholungen gibt es auch im Original nicht. Es fehlen das DTM- und das Langstreckenrennen als eigene Einträge, die Autos der Pakete `kc-*` und `pw-*` sowie die Strecken Corkscrew und Brondehach
und der `acura-nsx-sz`: Ihre Daten stehen nicht oder nicht ganz unter einer freien Lizenz.

## Bauen

```sh
source $KOS_BASE/environ.sh
make -C torcs                                          # build/torcs/dc/torcs.elf
make -C torcs data TORCS=/pfad/zu/torcs-1.3.7          # Strecken, Autos und Töne umwandeln, ein bis zwei Minuten (braucht g++)
make -C torcs creator                                  # Programm und Daten für den Creator
make -C torcs disc                                     # build/torcs/disc mit torcs.cdi und gdi/disc.gdi
```

`make -C torcs host` baut den Kern für den PC: ein Rennen ohne Bild, zum Prüfen von Physik und Fahrern. `make -C torcs tour1`
baut ein Programm, das im Emulator von selbst alle Strecken abfährt; was `tour2` bis `tour12` tun, steht in `sys/dc_tour.h`.

Eine echte Dreamcast hält an, wenn das Programm eine Zahl an einer Adresse liest, die nicht zu ihrer Größe passt; der
Emulator macht weiter. `make -C torcs tour2 ALIGN=1 OUT=../build/torcsalign` baut ein Programm, das solche Stellen mit
`[ALIGN]` ins Protokoll schreibt. Eine Zeile zu `tc_align.cpp` selbst muss immer dort stehen, sonst lief die Prüfung nicht.

| Ordner | |
|---|---|
| `sys` | Programm der Dreamcast: `dc_main` (Menüs, Rennen), `dc_render`, `dc_sound`, `dc_files`; `tc_*` verbindet es mit TORCS |
| `tools` | Wandler für Strecken, Autos, Texte und Töne |
| `../engine/torcs` | Quelltext von TORCS, Änderungen unter `DC_PORT` |

## Lizenz

Programm: GPL v2 oder neuer (TORCS), die Teile in `torcs/` GPL v3. Strecken und Autos: Free Art License.
Alle Urheber stehen in [CREDITS.md](CREDITS.md), auch auf der Disc.
