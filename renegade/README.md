# Command & Conquer: Renegade für die Dreamcast

Die Karte „Under“ aus der kostenlosen Mehrspieler-Demo von 2002, spielbar gegen
und mit Bots im C&C-Modus: zwei Seiten, zehn Gebäude, Credits und Kaufterminal.

Das ist **ein eigenes Programm für die Dreamcast, nicht die umgebaute Engine von
Westwood**. Ein Konverter liest die Daten der Demo: Karte, Lichtkarten, Figuren,
Animationen, Waffenwerte, Panzerungstabelle, Klänge. Dateiformate und Regeln folgen dem
[Quelltext von Electronic Arts](https://github.com/electronicarts/CnC_Renegade) (GPL v3 mit
Zusatzbedingungen).

**Hier sind keine Spieldaten enthalten.** Umgewandelte Daten und fertige Abbilder
gehören weiter Electronic Arts: nicht weitergeben und nicht einchecken.

### Prüfung für die echte Konsole

Die SH-4 hält an, wenn eine Zahl an einer Adresse liegt, die nicht zu ihrer Größe passt; Flycast macht weiter.
`make -C renegade ALIGN=1 OUT=../build/renegadealign` baut eine Version, die solche Stellen als `[ALIGN]` meldet
(Flycast mit `Dreamcast.RamMod32MB=yes`). Es darf nur die eine Zeile zu `ren_align.cpp` kommen, der Selbsttest.
Stand 29.12.2026: keine Funde.

## Stand

Läuft mit den 16 MB einer unveränderten Dreamcast, geprüft im Emulator Flycast:

- ganze Karte mit Innenräumen, Türen, Lichtkarten, Nebel
- 7 Soldaten je Seite, 10 Waffen, darunter Zeitbombe (C4) und Reparaturgerät
- 11 Fahrzeuge vom Humm-vee bis zum Mammut- und Tarnpanzer: kaufen, einsteigen, fahren,
  schießen; auch die Bots kaufen und fahren sie. Leere Fahrzeuge der Gegner darf man nehmen
- Mitfahrer, so viele Plätze wie im Original (Transporter vier, Tarnpanzer einer, sonst zwei). Transporter
  der Bots warten an der Fabrik auf Soldaten und bringen sie zum Gebäude des Gegners. Man kann bei ihnen
  mitfahren oder selbst fahren: Wer als Fahrer in der eigenen Basis hält, nimmt Bots mit
- Tempo, Beschleunigung und Lenkung aus den Daten des Originals: `tools/rendata/drive.py` rechnet mit Motor,
  Gewicht, Rädern und Reibung nach dessen Formeln
- zwei Sammler, die Tiberium holen; wird einer zerstört, fehlen dem Team die Credits
- Gebäude mit ihren Folgen: ohne Waffenfabrik oder Landebahn keine Fahrzeuge, ohne Kraftwerk schweigen Wachturm und Obelisk, ohne
  Kaserne oder Hand von Nod gibt es keine Soldaten gegen Credits
- Sieg durch Zerstören aller Gebäude oder nach Punkten, wenn die Zeit um ist
- 2 gegen 2 bis 10 gegen 10, drei Stärken der Bots
- Musik im Menü und im Spiel, im Menü regelbar; Motoren der Fahrzeuge in der Nähe, Tonhöhe nach
  dem Tempo; Ansagen nacheinander, die Musik wird dabei leiser

Noch offen oder anders als im Original:

- **Auf echter Hardware nicht ausprobiert.** In Flycast 60 Bilder je Sekunde bei
  6 gegen 6; die schwersten Stellen brauchen dort etwa 12 bis 14 von 16,7 ms. Flycast rechnet
  nicht taktgenau, die Konsole kann langsamer sein.
- Keine Ionenkanone, kein Atomschlag.
- **Fahrzeuge vereinfacht:** Sie federn, rutschen und kippen nicht; die Fahrwerte gelten für ebenen Boden.
  Mitfahrer schießen nicht. Es gibt keine Wracks und kein Frachtflugzeug über der Landebahn. Bots steigen gleich an der Fabrik ein, auch wenn sie noch auf dem Weg sind.
- **Kein Netzwerkspiel.** Die Bots sind neu; die Demo hat keine.
- In 320 Probespielen der Bots (2 gegen 2 bis 10 gegen 10) gewann GDI 151, Nod 169. Bei 6 gegen 6 und
  20 Minuten endet knapp die Hälfte, bevor die Zeit um ist, weil eine Seite alles verloren hat. Mit leichten Bots ist Nod im
  Vorteil (28 von 40).
- Der Wachturm hat im Original vier Kanonen, hier eine. Sie schießt schneller, je kleiner die Teams sind.
  Toter Winkel, Ladezeit und Reichweite des Obelisken sind die des Originals.
- Abschüsse des Wachturms und des Obelisken zählen 100 Punkte für das Team; das ist eine eigene Regel.
- Der Ton ist gemessen (Lautstärke, Spektrum, keine Aussetzer im Emulator), aber von niemandem angehört.
- **Die Musik ist nicht die des Spiels:** In der Demo ist keine. Siehe unten.
- Die Lichtkarten sind aufgehellt, spiegelnde Flächen matt, der Himmel ist ein Farbverlauf.
- Gesichter bewegen sich nicht.
- Die Tasten sind nur per Skript im Emulator gedrückt worden.
- Die Vollversion und der Einzelspieler gehen nicht.

## Musik

Der Konverter berechnet drei eigene Stücke (`tools/rendata/music.py`). Wer eigene Aufnahmen hat, legt
sie als mp3, ogg, flac oder wav in einen Ordner `Music` neben `ALWAYS.DAT`: mit „menu“ oder „options“
im Namen laufen sie im Menü, alle anderen im Spiel. Zusammen passen etwa neun Minuten auf die Disc,
der Rest wird abgeschnitten. Die Musik liegt im Arbeitsspeicher, das Laufwerk ruht während des Spiels.

## Steuerung

| Taste | Funktion |
|---|---|
| Stick | umsehen |
| Y, A, X, B | vorwärts, zurück, links, rechts |
| R | schießen, reparieren, C4 legen |
| L | ducken; Scharfschütze: Zielfernrohr |
| Steuerkreuz oben | springen |
| Steuerkreuz unten | nachladen |
| Steuerkreuz links | im eigenen Gebäude: Munition und Gesundheit auffüllen |
| Steuerkreuz rechts | nächste Waffe |
| START | Kaufterminal und Menü; links und rechts wechseln zwischen Soldaten und Fahrzeugen |

In den Menüs wählen und ändern Steuerkreuz oder Stick, A bestätigt, B geht zurück. Die Seite „Controls“ zeigt im
Hauptmenü und während einer Partie diese Belegung; dort lassen sich auch Drehgeschwindigkeit und Umkehren
einstellen. Der Controller darf in jedem Anschluss stecken: Es gilt der zuletzt benutzte.

Fahrzeuge gibt es nur an einem Terminal im eigenen Gebäude. Sie stehen nach fünf Sekunden
vor der Waffenfabrik oder auf der Landebahn. Im Fahrzeug gilt:

| Taste | Funktion |
|---|---|
| Steuerkreuz links | ein- und aussteigen |
| Y, A | vorwärts, rückwärts |
| X, B | nach links, nach rechts lenken |
| Stick | zielen; der Turm folgt, das kleine Kreuz zeigt, wohin er schon weist |
| R | schießen |
| L | zweite Waffe (Raketen des Mammutpanzers) |

Gebäude fallen am schnellsten von innen: C4 an das Terminal (Master Control Terminal) legen.

## Disc erstellen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md): Er lädt die Demo
(93 MB) auf Wunsch selbst aus dem Internet Archive, zeigt ihre Lizenz und baut das Abbild.

```sh
python tools/gdicreator/gdicreator.py --renegade ZIEL --gdi
```

Von Hand, mit KallistiOS, `genisoimage`, Python 3, numpy und Pillow:

```sh
source $KOS_BASE/environ.sh
make -C renegade
# Der Installer der Demo ist ein ZIP-Archiv, zum Beispiel mit 7z x entpacken
python3 -I renegade/tools/convert.py DEMO daten
renegade/tools/disc.sh build/renegade/renegade.elf daten abbild
```

## Prüfen

```sh
make -C renegade test DATA=../daten       # Spiel der Bots auf dem PC: Wege, Sprengen aller Gebäude
FLYCAST=scripts/flycast-flatpak.sh renegade/tools/tour.sh abbild/disc.gdi bilder
```

`tour.sh` braucht eine Disc mit `tour.txt` (viertes Argument von `disc.sh`) und macht
Bilder an den Stellen darin. Die Befehle stehen in `sys/ren_dc.cpp`.

## Aufbau

| Datei | Inhalt |
|---|---|
| `tools/rendata/` | Konverter: `mix` Archive, `w3d` Modelle, `persist` gespeicherte Objekte, `level` Karte, `ways` Wege der Bots, `figures` Figuren, `rules` Regeln, `sounds` Klänge, `music` Musik |
| `sys/ren_game`, `ren_ride`, `ren_bots`, `ren_world` | Spiel, Fahrzeuge, Bots, Kollision; laufen auch auf dem PC |
| `sys/ren_draw`, `ren_view`, `ren_sound`, `ren_dc` | Bild, Anzeigen, Ton, Programm für die Dreamcast |

(c) 2026 Pascal Papara. GPL v3 oder später. Command & Conquer und Renegade sind Marken
von Electronic Arts; dieses Projekt steht in keiner Verbindung dazu.
