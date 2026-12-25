# Descent 3 für die Dreamcast

Die [freigegebene Engine von Descent 3](https://github.com/DescentDevelopers/Descent3) (GPL v3) auf der
Dreamcast, mit den Daten der freien Demo.

> **Keine Spieldaten enthalten.** Die Demo lädt der Image Creator auf deinen PC. Die Daten gehören ihren
> Eigentümern: fertige Images nicht weitergeben.

**Stand:** Der Einzelspieler-Level der Demo läuft im Emulator Flycast mit 16 MB RAM, mit Menüs, Briefing, Automap,
Ton, Musik und Speichern. Auf echter Hardware und durch einen ganzen Level von Hand ist er noch nicht getestet.

## Disc bauen

Im Fenster des [Image Creators](../tools/gdicreator/README.md) „Descent-3-Disc erstellen (kostenlose Demo)“, oder:

```sh
python tools/gdicreator/gdicreator.py --descent3 ZIEL            # lädt die Demo (45 MB), baut GDI und CDI
python tools/gdicreator/gdicreator.py --descent3 ZIEL DEMOORDNER # d3demo.hog, extra13.hog und d3-linux.hog sind schon da
```

## Steuerung

Die Belegung lässt sich unter Options ändern.

| Controller | Flug | Menüs, Briefing, Automap |
|---|---|---|
| Stick | drehen | Zeiger |
| Steuerkreuz | seitwärts, hoch, runter | Pfeiltasten |
| R / L | vorwärts / rückwärts | |
| A | erste Waffe | klicken |
| B | zweite Waffe | zurück (Esc) |
| X | Leuchtkugel (beim Loslassen) | Leertaste |
| Y | Nachbrenner | nächstes Feld (Tab) |
| X + Y | Automap | |
| X + A / X + B | nächste erste / zweite Waffe | |
| X + links / rechts | rollen | |
| X + hoch / runter | Scheinwerfer / Blick nach hinten | |
| X + Start | Schnellspeichern (F9) | |
| Start | Mission abbrechen (Esc) | Enter |

**Tastatur und Maus** funktionieren gleichzeitig mit dem Controller und wie am PC: Pfeiltasten und Maus drehen,
A gibt Schub, Tab öffnet die Automap, F1 zeigt alle Tasten, F2 die Einstellungen. Umschalt + Tab öffnet Briefing
und Ziele, F9 speichert schnell, Alt + F2 speichert, Alt + F3 lädt.

## Speichern

Pilot und Einstellungen brauchen etwa 5 Blöcke der Memory Card, ein Spielstand etwa 80. Auf eine Karte passen also
zwei Spielstände, weitere kommen auf die nächste Karte. X + Start oder F9 fragt
beim ersten Mal nach dem Platz und überschreibt ihn danach. Speichern dauert etwa 7 Sekunden, Laden geht über
Load Game im Hauptmenü oder Alt + F3.

## Grenzen

- Nur die Demo: ein Level für einen Spieler. Kein Netzwerkspiel, keine Filme, keine Missionen von anderen.
- Klänge über 3 Sekunden haben die halbe, über 6 Sekunden ein Viertel der Abtastrate; über 12 Sekunden enden sie früher.
- Im Level sind etwa 550 KB RAM frei, außen etwa 450 KB.

## Aufbau

| Ort | Inhalt |
|---|---|
| `engine/descent3/` | die Engine; Änderungen für wenig Speicher |
| `descent3/sys/` | Grafik (PowerVR2), Ton (AICA), Eingabe, Memory Card, Dateien |
| `descent3/shim/` | kleiner Ersatz für die Bibliotheken der PC-Fassung |
| `tools/gdicreator/creator/descent3.py` | wandelt die Demo in `d3.pak` um und baut die Disc |

```sh
make -C descent3 all              # build/descent3-dreamcast/descent3.elf, braucht KallistiOS
make -C descent3 TARGET=host all  # Programm für den PC (32 Bit) für Tests ohne Emulator
make -C descent3 test             # Test des Packers für Spielstände
make -C descent3 creator          # Programm für den Image Creator
FLYCAST=scripts/flycast-flatpak.sh SCRIPT=ablauf.txt scripts/test-descent3.sh d3.pak 60
```

Den Ablauf eines Tests beschreibt eine Textdatei, die Befehle stehen in `descent3/sys/dc_test.cpp`.
