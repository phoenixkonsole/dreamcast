# Jedi Outcast und Jedi Academy für die Dreamcast

Portierung von *Star Wars Jedi Knight II: Jedi Outcast* und *Star Wars Jedi
Knight: Jedi Academy* auf Basis von [OpenJK](https://github.com/JACoders/OpenJK),
mit geteiltem Bildschirm für zwei Spieler. Der Code der Spiele liegt in
`engine/openjk/`, alles für die Dreamcast hier.

**Hier sind keine Spieldaten enthalten.** Gebraucht werden die kostenlosen
Demos für den PC. Der [Image Creator](../tools/gdicreator/README.md) lädt sie
und baut die Disc.

> **Lizenz der Demos:** Die von Jedi Outcast erlaubt ausdrücklich nicht, die
> Demo zu verändern oder abgeleitete Werke zu erstellen. Umgewandelte Daten und
> fertige Abbilder nicht weitergeben und nicht einchecken. Lies die Lizenz,
> bevor du sie annimmst.

## Was drin ist

| Spiel | Level der Demo |
|---|---|
| Jedi Outcast | `demo` |
| Jedi Academy | `t1_sour` (Tatooine), `t3_rift` (Corellia) |

- Ein oder zwei Spieler, jeder mit eigenem Controller (Anschluss A und B),
  eigener Ansicht und eigenen Anzeigen. Zu zweit ist der Bildschirm quer
  geteilt. Vier Spieler waren ausprobiert, liefen aber zu langsam.
- **Zusammen** durch den Level oder **gegeneinander**, einstellbar im Menü.
- Spieler 2 steigt mit L + Start auch mitten im Spiel ein.
- Beide Demos sind Einzelspieler. Der geteilte Bildschirm ist hier neu gebaut:
  Der zweite Spieler läuft im Spielcode für Einzelspieler mit.

## Speichern

Im Pausemenü „Save“, geladen wird dort oder im Hauptmenü. Es gibt drei Plätze
auf einer Memory Card (VMU) in Anschluss A1.

- Ein Spielstand braucht etwa 52 Blöcke (Jedi Academy) oder 88 (Jedi Outcast).
  Auf eine leere Karte passen also drei oder zwei.
- Das Schreiben dauert 7 bis 13 Sekunden, das Spiel läuft dabei weiter. Karte
  so lange stecken lassen, bis „Saved on memory card“ erscheint.
- Nach dem Tod geht es beim letzten Spielstand oder Kontrollpunkt des Levels
  weiter, sonst am Anfang. Kontrollpunkte liegen nur im Speicher der Konsole und
  sind nach dem Ausschalten weg. Ist wenig Speicher frei, entfallen sie.
- Zu zweit wird auch Spieler 2 gespeichert.

## Tasten

| Taste | Funktion |
|---|---|
| Stick | umsehen |
| Steuerkreuz | laufen |
| R / B | angreifen / zweiter Angriff |
| A | springen |
| X | benutzen |
| Y | Macht einsetzen |
| L kurz | nächste Waffe |
| L + A | ducken |
| L + B | Kampfstil des Lichtschwerts |
| L + X | Bacta |
| L + links/rechts | Macht wählen |
| L + oben/unten | Gegenstand benutzen / wählen |
| L + R | Machtstoß |
| L + Start | Spieler 2 kommt zu Spieler 1 |
| Start | Menü, in Filmszenen: überspringen (auch X) |

In den Menüs wählen Steuerkreuz oder Stick aus, links/rechts ändert einen Wert,
A bestätigt, B geht zurück. Was gewählt ist, liegt auf einem blauen Balken.
Start beginnt im Titel das Spiel und geht in den anderen Menüs zurück oder
weiter.

Die Seite „Controls“ im Titel und im Pausenmenü zeigt diese Tasten. Dort stellt
jeder Spieler ein, wie schnell der Stick umsieht und ob oben und unten
vertauscht sind. Nach dem Ausschalten gilt wieder die Voreinstellung.

Die Controller dürfen in jedem Anschluss stecken: Der erste gehört Spieler 1,
der nächste Spieler 2. An Arcade-Sticks ohne Schultertasten sind C und Z
dasselbe wie L und R.

## Stand

Läuft mit den **16 MB einer unveränderten Dreamcast**, geprüft im Emulator
Flycast.

- **Auf echter Hardware nicht ausprobiert.**
- **Meist etwa 30 Bilder pro Sekunde** in Flycast: allein 46 in Jedi Outcast und
  28 bis 38 in Jedi Academy (23, wo viel zu sehen ist), zu zweit 23 bis 29, im
  Freien auf Tatooine aber nur 17 bis 18. Flycast rechnet nicht taktgenau, die
  Konsole kann langsamer sein.
- Die Tasten hat im Emulator ein Skript gedrückt, auch zu zweit. Niemand hat
  bisher einen Level bis zum Ende gespielt.
- Den Ton hat noch niemand angehört.
- Es fehlen: nachgebende Körper (Ragdolls) und Brandspuren an Wänden. Was
  weit weg ist, hat weniger Ecken, bei vollem Speicher des Grafikchips noch
  weniger. Zu zweit fallen Glanz und bewegtes Licht weg.
- Die Vollversionen laufen nicht.

## Bauen

Gebraucht werden KallistiOS, `genisoimage` und Python 3 mit den Paketen aus
`tools/gdicreator/requirements.txt`. `GAME` ist `jk2` oder `ja`.

```sh
source $KOS_BASE/environ.sh
make -C jediknight dc GAME=ja -j4

# Daten umwandeln (ein bis zwei Minuten), dann ein Abbild zum Testen
python3 jediknight/tools/convert.py --help
jediknight/tools/make-disc.sh ja DATEN ABBILD "+map t1_sour"

# Programm in den Image Creator übernehmen
make -C jediknight creator GAME=ja
```

`make -C jediknight host GAME=ja` baut dasselbe Spiel für Linux, ohne Fenster,
mit Bildern als Dateien: gut zum Suchen von Fehlern.

## Zahlen an unpassenden Adressen

Die SH-4 bricht ab, wenn eine Vier-Byte-Zahl nicht an einer durch vier teilbaren Adresse
liegt. Flycast macht einfach weiter, der Fehler fällt dort also nicht auf. Die Prüfung:

```bash
make -C jediknight dc GAME=ja ALIGN=1 OUT=../build/jkalign/ja
```

Das Programm ist größer und braucht in Flycast `Dreamcast.RamMod32MB=yes`. Jede Stelle steht
einmal als `[ALIGN]` im Protokoll. Eine Zeile zu `jk_align.cpp` kommt immer: der Selbsttest.
So gefunden und behoben: feste Texte im Speicher der Engine (schon vor dem ersten Bild), die
Skripte der Level und die Pakete zwischen Spiel und Anzeige.

## Aufbau

| Pfad | Inhalt |
|---|---|
| `sys/jk_gl.cpp`, `jk_pvr.cpp` | OpenGL 1.1, wie der Renderer es braucht, für die PowerVR2 |
| `sys/jk_pad.cpp`, `jk_stream.cpp` | Controller, Ton und Musik |
| `sys/jk_save.cpp`, `jk_pack.h` | Spielstände packen und auf die Memory Card schreiben |
| `sys/jk_small.cpp` | eigener Bereich für kleine Speicherstücke |
| `tools/jkdata/` | Umwandlung von Leveln, Texturen, Figuren und Tönen, Auspacken der Demos |
| `../engine/openjk/shared/jk/` | Mitspieler, Ansichten, Menü |

Änderungen an OpenJK stehen hinter `JK_PORT`.

## Lizenz

OpenJK steht unter der GPL Version 2, das Programm auf der Disc also auch. Die
Dateien in `sys/` stehen unter GPL-2.0-or-later. Die Werkzeuge in `tools/`
stehen unter der GPL Version 3 oder neuer, wo in der Datei nichts anderes
steht. Star Wars und Jedi Knight sind Marken von Lucasfilm; dieses Projekt hat
nichts mit Lucasfilm oder Raven Software zu tun.
