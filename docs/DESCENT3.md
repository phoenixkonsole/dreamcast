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

Alles lässt sich allein mit dem Controller bedienen, egal in welchem Anschluss er steckt.

| Controller | Flug | Menüs | Briefing | Automap |
|---|---|---|---|---|
| Steuerkreuz | seitwärts, hoch, runter | zum nächsten Feld (gelber Rahmen) | blättern, Text rollen | seitwärts, hoch, runter |
| A | erste Waffe | auswählen | weiter | Gelände an/aus |
| B | zweite Waffe | zurück | beenden | zurück |
| Start | Menü | auswählen | weiter | zurück |
| Stick | drehen | Zeiger frei bewegen | | drehen |
| R / L | vorwärts / rückwärts | | | vorwärts / rückwärts |
| X | Leuchtkugel (beim Loslassen) | | | Ansicht gerade richten |
| Y | Nachbrenner | | | zurück zum Schiff |
| X + Y | Automap | | | |
| X + A / X + B | nächste erste / zweite Waffe | | | |
| X + links / rechts | rollen | | | |
| X + hoch / runter | Scheinwerfer / Blick nach hinten | | | |
| X + Start | Schnellspeichern (F9) | | | |

- **Start im Flug** öffnet ein Menü: weiter, Optionen, Controller, speichern, laden, Briefing und Ziele, Automap,
  Guide-Bot, Mission beenden.
- **Controller** (dort und unter Options) zeigt die Belegung und stellt Empfindlichkeit und „hoch/runter umkehren“ ein.
  Einzelne Tasten ändert Options → Config: Feld wählen, A, dann die neue Taste; „?“ löscht sie oder kehrt eine Achse um.
- **Regler:** A auf − oder +, gedrückt halten geht schneller.
- **Schreiben ohne Tastatur** (Pilot, Spielstand, Adresse): A auf dem Feld, dann hoch/runter = Zeichen, rechts =
  nächstes, links = löschen, A = fertig.

**Tastatur und Maus** funktionieren gleichzeitig mit dem Controller und wie am PC: Pfeiltasten und Maus drehen,
A gibt Schub, Tab öffnet die Automap, F1 zeigt alle Tasten, F2 die Einstellungen. Umschalt + Tab öffnet Briefing
und Ziele, F9 speichert schnell, Alt + F2 speichert, Alt + F3 lädt.

## Vorführung

Wer das Hauptmenü 45 Sekunden nicht anrührt, sieht das Spiel von selbst: Ein Autopilot kämpft eine Minute lang an
fünf Stellen des Levels, danach kommt das Menü zurück. Jede Taste, der Stick und die Maus beenden die Vorführung,
während des Ladens erst danach. Auf die Memory Card schreibt sie nichts. „View Demo“ im Menü ist etwas anderes und
spielt Aufzeichnungen ab; die Demo enthält keine.

## Speichern

Pilot und Einstellungen brauchen etwa 5 Blöcke der Memory Card, ein Spielstand etwa 80. Auf eine Karte passen also
zwei Spielstände, weitere kommen auf die nächste Karte. X + Start oder F9 fragt
beim ersten Mal nach dem Platz und überschreibt ihn danach. Speichern dauert etwa 7 Sekunden, Laden geht über
Load Game im Hauptmenü oder Alt + F3.

## Netzwerkspiel

Anarchy (jeder gegen jeden) in den Arenen Taurus und The Core, mit Broadband Adapter oder LAN Adapter an einem
Router mit DHCP. Modem und Internetsuche fehlen.

1. **Multiplayer → Direct TCP/IP** öffnen. Die erste Dreamcast wählt „Start a New Game“, dann „Start Game“.
2. Die anderen sehen die Partie nach kurzer Zeit in der Liste: auswählen und „Join Selected“. Fehlt sie dort, hilft
   die Adresse des ersten Geräts im Feld „Search for Games at Address“ (Tastatur).
3. Die erste Dreamcast klickt im Fenster „Waiting for Players“ auf „Start Game“.

Getestet im Emulator mit zwei Dreamcasts, und mit einer Dreamcast bei einer Partie der PC-Testfassung aus diesem
Repository. Mit mehr als zwei Spielern, auf echter Hardware und mit der Originalfassung am PC ist es nicht getestet.

Im Emulator Flycast 2.7 kann eine Netzwerkpartie abstürzen, manchmal schon nach einer Minute („spurious RESET exception“ oder
„unhandled IRQ“). Das passiert auch einem Programm ohne Spiel, das nur Pakete empfängt, liegt also am emulierten
Broadband Adapter oder seinem Treiber.

## Grenzen

- Nur die Demo: ein Level für einen Spieler, zwei Arenen für das Netzwerkspiel. Keine Filme, keine weiteren Missionen.
- Von den Klängen über 3 Sekunden spielen höchstens sechs gleichzeitig ganz; ein weiterer endet nach 3 Sekunden.
- Im Level sind etwa 500 KB RAM frei, in einem großen Kampf 200 KB. Wer vorher im Mehrspielermenü war,
  hat etwa 200 KB weniger, bis die Konsole neu startet.

## Aufbau

| Ort | Inhalt |
|---|---|
| `engine/descent3/` | die Engine; Änderungen für wenig Speicher |
| `descent3/sys/` | Grafik (PowerVR2), Ton (AICA), Eingabe, Memory Card, Dateien |
| `engine/descent3/netgames/`, `netcon/` | Regeln und Verbindung des Netzwerkspiels; eigene Dateien (`.ovl`) auf der Disc |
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
