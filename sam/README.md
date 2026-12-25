# Serious Sam: The First Encounter für Dreamcast (inoffiziell)

Port der von Croteam unter GPL v2 freigegebenen
[Serious Engine 1.10](https://github.com/Croteam-official/Serious-Engine) samt
Spiellogik von „The First Encounter“. Grundlage ist der portable Zweig von
[icculus](https://github.com/icculus/serious-engine), siehe
[engine/serious/UPSTREAM](../engine/serious/UPSTREAM).

> **Keine Spieldaten enthalten.** Du brauchst deine eigene Kopie des Spiels oder
> die Demo. Umgewandelte Daten und fertige Images gehören Croteam und dürfen
> nicht weitergegeben werden.

## Stand

Getestet mit der **Demo** im Emulator Flycast. **Nicht getestet** sind die Vollversion
und echte Hardware. Ziel ist eine unveränderte Dreamcast mit 16 MB, ohne
Speichererweiterung. Größere Level der Vollversion können daran scheitern:
`KarnakDemo` belegt in den großen Kämpfen 13,0 der rund 13,2 MB.

| Teil | Stand |
|---|---|
| Titel, Levelauswahl, Schwierigkeit, Pause | ✅ |
| Level, Gegner, Waffen, Gegenstände, HUD | ✅ mit den Leveln der Demo |
| Ton und Musik | ✅, Ende und Schleife der Musik ungeprüft |
| Speichern auf der Speicherkarte | ✅ mitten im Level, mit Gegnern und Türen; 9 bis 66 Blöcke in den Leveln der Demo |
| Wechsel ins nächste Level | ✅ mit einem selbst gebauten Testlevel, die Demo hat keinen |
| NETRICSA, Spiegel, Mehrspieler | fehlt |
| The Second Encounter | geht nicht |

Bildzeit in Flycast: `KarnakDemo` am Start etwa 21 ms, `DesertTemple` bis 71 ms.
Auf der Konsole kann es langsamer sein.

### Die großen Kämpfe in `KarnakDemo`

Gemessen in Flycast mit 16 MB, die Kämpfe von einem Testprogramm ausgelöst, der Spieler
dreht sich und schießt. „Frei“ ist der kleinste Wert freier Speicher, in Stücken.

| Kampf | Gegner zugleich | Bildzeit im Mittel | längstes Mittel über 25 Bilder | Frei |
|---|---|---|---|---|
| Falle mit den 60 Kopflosen (Start 15) | 54 | 35 ms | 64 ms | 206 KB |
| Kamikaze vor dem Tempel (Start 19) | 50 | 36 ms | 54 ms | 289 KB |
| Knochenmänner und Skorpione (Start 19) | 54 | 37 ms | 52 ms | 287 KB |
| Vögel im Tempel (Start 20) | 59 | 21 ms | 28 ms | 264 KB |
| Hof mit dem Wasserbecken (Start 14) | 65 | 37 ms | 58 ms | 361 KB |
| alle Kämpfe im Freien und im Hof auf einmal, 73 s Spielzeit | 167 | 66 ms | 114 ms | 136 KB |

Beim ersten Anblick eines neuen Ortes steht das Bild bis zu 170 ms, dann werden
Schatten berechnet. Speichern und Fortsetzen mitten im Kampf geht, mit 50 Gegnern
66 Blöcke.

Skelett-Modelle und Gelände der Engine kamen erst nach diesem Spiel. Sie sind nicht im
Programm; was der Rest davon aufruft, steht in `notthere.txt`.

## Image erstellen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md): Spielordner
(der mit den `.gro`-Dateien) wählen, „Image erstellen“.

Von Hand, mit KallistiOS, `genisoimage` und `pip install -r tools/gdicreator/requirements.txt`:

```sh
source $KOS_BASE/environ.sh
make -C sam                                  # build/sam/dc/sam.elf
python3 tools/sedc/convert.py SPIELORDNER out/sam-data
sam/make-disc.sh out/sam-data out/sam        # out/sam/disc.gdi
make -C sam creator                          # Programm für den Image Creator erneuern
make -C sam host                             # 32-Bit-Linux-Programm zum Prüfen (g++-multilib)
```

## Steuerung

| Eingabe | Funktion |
|---|---|
| Analogstick | Umsehen |
| Y / A / X / B | Vor / zurück / links / rechts |
| R | Schießen, nach dem Tod: weiter ab dem letzten Spielstand |
| L | Springen, schwimmen nach oben |
| Steuerkreuz oben / unten | Benutzen / ducken |
| Steuerkreuz links / rechts | Vorige / nächste Waffe |
| Start | Pause, dort auch „Save game“ |

## Spielstände

Am Anfang jedes Levels wird von selbst gespeichert (2 Blöcke), jederzeit sonst im
Pausenmenü. Es gibt einen Spielstand; „Continue“ im Titelmenü lädt ihn. „Restart level“
beginnt das Level von vorn. Liegen auf mehreren Karten Spielstände, gilt der neueste.

Ein Spielstand der Engine hat bis zu 3 MB. Gespeichert werden deshalb nur die Objekte,
die sich seit dem Levelstart geändert haben, gepackt als `.xz` (`sam_state.cpp`,
`sam_xz.cpp`). Das Speichern dauert in `KarnakDemo` bis 1,4 s ohne das Schreiben auf die Karte.

## Aufbau

| Ordner | Inhalt |
|---|---|
| `engine/serious/` | Engine, Klassen (`.es`) und Spiel, Änderungen unter `SAM_PORT` |
| `sam/sys/` | Dreamcast: Grafik (PowerVR2), Ton (AICA), Disc, Eingabe, Menü, Speicherkarte |
| `tools/sedc/` | Konverter: Texturen, Modelle, Töne, Reihenfolge der Dateien auf der Disc |

Nach dem Laden des ersten Levels ist der Speicher zerstückelt. Deshalb startet das
Programm vor jedem weiteren Level neu (`sam_restart.cpp`) und nimmt mit, was
der Spieler hat.

## Lizenz

`engine/serious` und `sam`: GPL v2, siehe [COPYING.txt](../engine/serious/COPYING.txt).
Serious Sam ist eine Marke von Croteam. Dieses Projekt steht in keiner Verbindung zu
Croteam oder Devolver Digital.
