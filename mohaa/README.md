# Medal of Honor: Allied Assault für Dreamcast (inoffiziell, in Arbeit)

Liest die Originaldaten deiner eigenen Kopie oder der frei erhältlichen
Einzelspieler-Demo und zeigt sie auf der Dreamcast.

> **Keine Spieldaten enthalten.** Das Repository enthält nur Programm und
> Konverter. Demo, umgewandelte Dateien und Disc-Images gehören Electronic Arts
> und dürfen nicht weitergegeben werden. `out/` und `build/` sind von git
> ausgeschlossen.

## Stand

Meilenstein 1: Die Karte der Demo (`m3l3`) läuft als begehbare Umgebung.

| Teil | Stand |
|---|---|
| Welt, gekrümmte Flächen, Gelände | ✅ |
| Lightmaps, Nebel und Sichtweite aus dem Kartenskript | ✅ |
| Statische Modelle (`.tik`/`.skd`) mit ihrem Licht | ✅, das ältere `.skb` fehlt |
| Sichtbarkeit (PVS), Kollision, Gehen, Stufen, Springen | ✅ |
| Türen, Objekte und andere bewegliche Teile | fehlt |
| Figuren, Animationen (`newanim/*.skc`, komprimiert) | fehlt |
| Skripte (`.scr`), Gegner, Waffen, Ton, Menüs | fehlt |
| Karten der Vollversion (BSP-Version 19) | fehlt |

Das Programm hier ist neu geschrieben und enthält keinen Code der
Originalengine. Für Skripte und Spiellogik ist eine vorhandene
GPL-Engine die richtige Grundlage, kein Nachbau.

## Bauen

```sh
# 1. Demo entpacken (die CAB-Dateien des Installers), z. B. mit unshield
unshield -d mohaa-demo x data1.cab
# 2. umwandeln: braucht Python 3, numpy, Pillow
mohaa/tools/convert.py mohaa-demo m3l3 out/mohaa
# 3. auf dem PC prüfen
make -C mohaa check MAP=../out/mohaa/map.dat
# 4. Programm und lokales Disc-Image (KallistiOS, genisoimage)
source $KOS_BASE/environ.sh && make -C mohaa disc DATA=out/mohaa
```

| Eingabe | Funktion |
|---|---|
| Analogstick | Umsehen |
| Steuerkreuz oder Y/A/X/B | Gehen |
| R | Springen |
| Start | Zurück zum Startpunkt |

## Messwerte

Flycast 2.7, Karte `m3l3`. Auf echter Hardware noch nicht getestet, dort kann
es langsamer sein.

| | |
|---|---:|
| Kartendaten im Hauptspeicher | 3,4 MB |
| Programm (Code, Daten, BSS) | 0,3 MB |
| Texturen und Lightmaps im Videospeicher | 2,2 MB, danach 1,3 MB frei |
| Bildzeit an acht Orten der Karte | 16,7 bis 18,6 ms |
| Dichtester gefundener Ort (33.000 Eckpunkte) | 26,8 ms |
| Bewegung und Kollision je Bild | 0,3 ms |

`mohaa/tools/tour.sh` fährt eine Liste von Orten in Flycast ab und misst sie.

Bekannte Einschränkungen: Der Himmel wird nur ohne Nebel gezeichnet. Laub und
Zäune haben harte Kanten. Die Beleuchtung ist für Fernseher aufgehellt
(`GAMMA` im Konverter). Gekrümmte Flächen halten den Spieler nur auf, wo die
Karte dort auch Brushes hat.

Die Dateiformate stehen in [docs/FORMAT.md](docs/FORMAT.md).
