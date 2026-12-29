# Cro-Mag Rally für die Dreamcast

Höhlenmenschen fahren um die Wette: das vollständige Spiel von Pangea Software in der freien Neuausgabe von
[Iliyas Jorio](https://github.com/jorio/CroMagRally) (Version 3.0.2), mit neun Strecken, acht Arenen und elf Fahrzeugen.
**Bis zu vier Spieler** fahren an einer Konsole im geteilten Bild, jeder mit seinem Controller.

Alles aus dem Original ist dabei: Turnier, Übung, Rennen, beide Fangspiele, Überleben, Feuerraub, Bestenliste, Musik
und Texte in sechs Sprachen, auch auf Deutsch. Nur das Netzwerkspiel fehlt.

## Disc bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md), Eintrag „Cro-Mag Rally“:

```sh
python tools/gdicreator/gdicreator.py --cromag ZIEL                  # lädt das Spiel (144 MB) und wandelt es um
python tools/gdicreator/gdicreator.py --cromag ZIEL /pfad/CroMagRally # mit vorhandenem Ordner
```

Programm selbst übersetzen, mit KallistiOS:

```sh
make -C cromag            # holt den Quelltext des Spiels und wendet patches/cromag.patch an
make -C cromag creator    # Programm für den Creator
```

## Steuerung

| | |
|---|---|
| Stick, Steuerkreuz links und rechts | lenken |
| A | Gas; in Menüs auswählen, ebenso Start |
| B | rückwärts; in Menüs zurück |
| R | bremsen |
| Y / X | Waffe nach vorn / nach hinten |
| L | zurückschauen |
| Steuerkreuz oben | Kamera |
| Start | Pause |
| A + B + X + Y + Start | zurück ins Dreamcast-Menü |

Die Belegung lässt sich im Spiel ändern (Options, Settings, Controls). Für zwei bis vier Spieler: „Play“, Zahl der
Spieler, Spielart. Fehlen Controller, wartet das Spiel, bis sie eingesteckt sind. Die Spieler folgen der
Reihe der Anschlüsse, gleich welche belegt sind; allein geht jeder Controller. Wer seinen im Rennen aus- und wieder
einsteckt, bleibt derselbe Spieler. Fortschritt, Einstellungen und
Bestenliste liegen auf der Memory Card (VMU), zusammen 16 Blöcke.

## Stand

Getestet in Flycast, **nicht auf einer echten Konsole**. Dort wird es langsamer sein, weil Flycast Wartezeiten des
Speichers nicht nachbildet.

- `make -C cromag ALIGN=1` sucht Zugriffe auf krumme Adressen, die nur die echte Konsole anhalten (`sys/align.cpp`).
  Ergebnis: keine. Durchlaufen wurden Start, Menüs, alle 17 Strecken und Arenen zu viert, ein bis drei Spieler, zwei
  Rennen bis zur Bestzeit, Turnier, Kampfarten, Speichern und Laden. Fertige Bibliotheken prüft das nur an ihren Eingängen.
- Alle 17 Strecken und Arenen laden und laufen mit vier Spielern. Ein ganzes Rennen über drei Runden mit vier
  Autopiloten lief bis zur Siegerwertung durch.
- Bildrate in Flycast: allein bis zu dritt durchgehend 60 (auf der Wüstenstrecke gemessen), zu viert auf etwa
  der Hälfte der 17 Strecken und Arenen fast durchgehend 60. Auf den übrigen, vor allem auf den Rennstrecken, wechselt
  das Spiel zu viert für einen Teil des Rennens oder ganz auf gleichmäßige 30.
- Die Bilder kommen im festen Takt des Bildschirms (`keep_pace` in `sys/gl.c`). Wird es knapp, sinken zuerst die
  Einzelheiten in der Ferne. Reicht das nicht, gilt für den Rest des Rennens jeder zweite Takt, zurück geht es
  höchstens einmal.
- Zu dritt und zu viert ist die Sicht etwas kürzer, ferner Boden gröber und Rauch sparsamer. Modelle, die im
  Bild klein sind, zeichnet das Spiel in einfacheren Fassungen, die der Creator anlegt (`creator/simpler.py`). Der Grafikchip kann je Bild
  nur eine feste Menge Dreiecke speichern. Reicht sie nicht, kommt die Sichtgrenze näher.
- Texturen sind kleiner und komprimiert, die Strecken dadurch weicher als am PC.

## Aufbau

| | |
|---|---|
| `fetch.sh`, `patches/` | Quelltext des Spiels vom festgelegten Stand und die Änderungen daran |
| `sys/gl.c` | die benutzten Teile von OpenGL auf dem PowerVR, mit SH-4-Assembler |
| `sys/sound.c`, `pomme.c`, `sdl.c` | Ton (AICA), Dateien und Memory Card, Controller |
| `tools/` | Discs, Bilder aus Flycast und Profile für Tests, siehe Anfang des Makefiles |
| `../tools/gdicreator/creator/cromag.py` | wandelt Texturen, Modelle, Boden und Ton um |

## Lizenz

Cro-Mag Rally: © Pangea Software, Neuausgabe von Iliyas Jorio, unter
[CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/). Der Patch und das fertige Programm stehen deshalb
unter derselben Lizenz: Namen nennen, **nicht verkaufen**, unter gleichen Bedingungen weitergeben. Das gilt auch für die
fertigen Discs; der Lizenztext liegt als `LICENSE.TXT` darauf. Die eigenen Dateien in `sys/` stehen unter der MIT-Lizenz.
Quelltext und Daten des Spiels liegen nicht in diesem Repository.
