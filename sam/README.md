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
`KarnakDemo` belegt im Spiel 12,9 der rund 13,1 MB.

| Teil | Stand |
|---|---|
| Titel, Levelauswahl, Schwierigkeit, Pause | ✅ |
| Level, Gegner, Waffen, Gegenstände, HUD | ✅ mit den Leveln der Demo |
| Ton und Musik | ✅, Ende und Schleife der Musik ungeprüft |
| Speichern auf der Speicherkarte | ✅ mitten im Level, mit Gegnern und Türen; 9 bis 42 Blöcke in den Leveln der Demo |
| Wechsel ins nächste Level | ✅ mit einem selbst gebauten Testlevel, die Demo hat keinen |
| NETRICSA, Spiegel, Mehrspieler | fehlt |
| The Second Encounter | geht nicht |

Bildzeit in Flycast: `KarnakDemo` am Start etwa 21 ms, `DesertTemple` bis 71 ms.
Auf der Konsole kann es langsamer sein.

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
`sam_xz.cpp`). Das Speichern dauert in `KarnakDemo` 1,2 s ohne das Schreiben auf die Karte.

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
