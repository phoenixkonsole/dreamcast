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
`KarnakDemo` belegt in den Aufzeichnungen der Demo bis zu 11,7 der rund 13,2 MB.

| Teil | Stand |
|---|---|
| Titel, Levelauswahl, Schwierigkeit, Pause | ✅ |
| Level, Gegner, Waffen, Gegenstände, HUD | ✅ mit den Leveln der Demo |
| Ton und Musik | ✅ auch Ende und Schleife der Musik; Geräusche hinter dem Spieler klingen nicht dumpfer als davor |
| Speichern auf der Speicherkarte | ✅ mitten im Level, mit Gegnern und Türen; 9 bis 66 Blöcke in den Leveln der Demo |
| Wechsel ins nächste Level | ✅ mit einem selbst gebauten Testlevel, die Demo hat keinen |
| Aufgezeichnete Spiele im Titel | ✅ mit denen der Demo |
| NETRICSA | ✅ Texte, Bilder, drehende Modelle, Karte und Statistik; auch am Ende eines Levels und des Spiels |
| Spiegel und Teleporter | ✅ zeigen, was dahinter liegt; Bildzeit dabei 25 bis 53 ms in `TechTest` |
| Mehrspieler auf geteiltem Bildschirm | ✅ zwei bis vier Spieler, siehe unten |
| Mehrspieler über Netzwerk | fehlt |
| The Second Encounter | geht nicht |

Bildzeit in Flycast: `KarnakDemo` am Start etwa 17 ms, `DesertTemple` etwa 30 ms.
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

Die Tabelle stammt von einer älteren Fassung. Seither wurde es schneller. Die fünf
Aufzeichnungen der Demo, alle mitten in Kämpfen, in Flycast:

| Aufzeichnung | Bildzeit im Mittel | 95 % der Bilder unter | längstes Bild |
|---|---|---|---|
| 1 | 33 ms | 50 ms | 79 ms |
| 2, mit einem Teleporter | 46 ms | 71 ms | 104 ms |
| 3 | 40 ms | 52 ms | 66 ms |
| 4 | 32 ms | 43 ms | 67 ms |
| 5 | 26 ms | 35 ms | 55 ms |

Beim ersten Anblick eines neuen Ortes steht das Bild bis zu 170 ms, dann werden
Schatten berechnet. Speichern und Fortsetzen mitten im Kampf geht, mit 50 Gegnern
66 Blöcke.

Skelett-Modelle und Gelände der Engine kamen erst nach diesem Spiel. Sie sind nicht im
Programm; was der Rest davon aufruft, steht in `notthere.txt`.

### Mehrspieler

„Split screen“ im Titelmenü, mit einem Controller je Spieler. Gemeinsam („Cooperative“)
durch die Level des Spiels, oder gegeneinander nach Punkten („Scorematch“) oder
Abschüssen („Fragmatch“) in den Leveln unter `Levels/Deathmatch`. Wer stirbt, macht mit R
weiter. Gespeichert wird nicht, ein Spielstand für einen Spieler bleibt erhalten.
NETRICSA gibt es dabei nur als Endwertung.

Gemessen in Flycast, 16 MB:

| Spiel | Bildzeit |
|---|---|
| zwei Spieler, `DesertTemple`, drinnen | 16 ms |
| zwei Spieler, `KarnakDemo` am Anfang | 28 ms |
| zwei Spieler, `KarnakDemo`, Kämpfe im Freien | 40 bis 70 ms |
| drei Spieler, `DesertTemple`, zwei sehen ins Freie | 78 ms |
| vier Spieler, `KarnakDemo` am Anfang | 52 bis 68 ms |
| vier Spieler, `KarnakDemo`, Kämpfe | 105 bis 128 ms |

Zu viert ruckelt es in den großen Kämpfen also deutlich. Die Spielzeit läuft trotzdem
richtig weiter. Ab drei Spielern fallen Glanz, Spiegelungen auf Modellen und die dritte
Texturschicht weg, und Modelle werden früher gröber. Belegt sind dabei bis 12,4 MB.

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

Alle Menüs gehen mit Steuerkreuz oder Stick, A wählt, B geht zurück. Festhalten blättert
weiter. In der Pause geht es mit START wieder ins Spiel.

| Eingabe | Funktion |
|---|---|
| Analogstick | Umsehen |
| Y / A / X / B | Vor / zurück / links / rechts |
| R | Schießen, nach dem Tod: weiter ab dem letzten Spielstand |
| L | Springen, schwimmen nach oben |
| Steuerkreuz oben / unten | Benutzen, sonst NETRICSA / ducken |
| Steuerkreuz links / rechts | Vorige / nächste Waffe |
| Start | Pause, dort auch „Save game“; zu mehreren hält jeder Controller das Spiel an |

In NETRICSA:

| Eingabe | Funktion |
|---|---|
| Steuerkreuz links / rechts | Thema |
| Steuerkreuz oben / unten | Nachricht |
| Analogstick, L / R | Text zeilenweise, seitenweise |
| A | nächste ungelesene Nachricht, sonst zurück ins Spiel |
| B, Start | zurück ins Spiel |

„Controls“ im Titelmenü und in der Pause zeigt die Belegung und stellt für jeden der vier
Controller getrennt ein: Umsehen mit dem Stick oder mit A B X Y (dann läuft man mit dem
Stick), Tempo beim Umsehen (1 bis 10), oben und unten vertauscht, Schießen mit R oder L.
Das steht in einer eigenen Datei auf der Speicherkarte (`SERIOUSSAM_C`, 2 Blöcke), ohne
Karte gilt es bis zum Ausschalten. Oben am Stick heißt nach oben sehen; bis 1.9 war es
umgekehrt.

Manche Level, auch `KarnakDemo`, beginnen wie auf dem PC in NETRICSA.

Drückt im Titelmenü 30 Sekunden niemand etwas, spielt das Programm reihum die Aufzeichnungen
`Demos/Auto-Demo*.dem` des Spiels ab. Jede Taste führt zurück. Auf der Konsole
rechnet das Spiel etwas anders als auf dem PC, die Aufzeichnung läuft deshalb mit der Zeit
auseinander; Sam ist dabei unverwundbar.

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
| `tools/sedc/` | Konverter: Texturen (bis 256 Pixel, mit Mipmaps), Modelle, Töne, Reihenfolge der Dateien auf der Disc |

Was sich von der Disc nicht lesen lässt, liest das Programm bis zu sechsmal neu
(`sam_disc.cpp`). Hilft das nicht, sagt ein Bild, dass die Disc nicht lesbar ist, statt mit
Lücken in den Daten weiterzumachen. `SAM_DISC_FAIL=7` lässt zum Prüfen jeden siebten Zugriff
scheitern, `1` alle; `SAM_DISC=1` macht Flycast so langsam wie ein echtes Laufwerk.

Nach dem Laden des ersten Levels ist der Speicher zerstückelt. Deshalb startet das
Programm vor jedem weiteren Level neu (`sam_restart.cpp`) und nimmt mit, was
der Spieler hat.

Vieles in einem Level ist mehrfach gleich und wird nur einmal gehalten: die Textur-Angaben
und Dreieckslisten der Flächen und die Modelle, die nur der Editor zeigt. Das spart in
`KarnakDemo` 1 MB. Wer eine Angabe ändert, bekommt vorher eine eigene (`Own()` in `Brush.h`).

Die berechneten Schatten liegen nur im Videospeicher, solange kein bewegtes Licht auf sie
fällt. Wird der Speicher trotzdem knapp, gibt das Programm die am längsten nicht
gesehenen auf und berechnet sie später neu.

Zum Messen, in `SAM.INI`: `SAM_DEMO_WAIT=1` (Sekunden bis zur Aufzeichnung) und
`SAM_DEMO_FIRST=3` (mit welcher es beginnt).

## Lizenz

`engine/serious` und `sam`: GPL v2, siehe [COPYING.txt](../engine/serious/COPYING.txt).
Serious Sam ist eine Marke von Croteam. Dieses Projekt steht in keiner Verbindung zu
Croteam oder Devolver Digital.

## Wenn es auf der Konsole stehen bleibt

Eine echte Konsole hält bei Zugriffen an, die der Emulator durchlässt, etwa einer Zahl von
vier Byte an einer Adresse, die nicht durch vier teilbar ist. Bis Version 1.8 blieb das Bild
deshalb auf der Konsole schwarz. Zum Suchen:

    make -C sam dc ALIGN=1 OUT=../build/samalign

Das Programm meldet solche Stellen auf der seriellen Schnittstelle. Es ist so groß, dass
Flycast `Dreamcast.RamMod32MB=yes` braucht. Eine Zeile zu `sam_align.cpp` kommt immer: der
Beweis, dass die Prüfung arbeitet. `SAM_DISC=1` macht das Lesen so langsam wie ein echtes
Laufwerk.

Bleibt das Spiel stehen, zeigt ein blauer Bildschirm (`sys/sam_crash.cpp`) den Grund und die
Adressen; `sh-elf-addr2line -Cfpe sam.elf ADRESSE...` nennt die Stellen im selben Stand.
`SAM_CRASH=1` zeigt ihn zur Probe (Flycast: `rend.EmulateFramebuffer=yes`).

### Die Prüfung in einem anderen Port

1. `sys/sam_align.cpp` kopieren und `SAM_ALIGN` darin umbenennen. Die Datei ist für sich
   allein lauffähig, sie braucht nur KallistiOS und muss C++ sein.
2. Bei `ALIGN=1` alles mit `-DNAME_ALIGN -fsanitize=alignment` übersetzen, in einen eigenen
   Ordner. Zum Binden kommen die `--wrap` aus dem `Makefile` hier dazu (`ALIGN_WRAP`).
3. Bricht der Compiler bei einer Datei mit `internal compiler error` ab, diese mit `-O1`
   übersetzen.
4. In Flycast mit `Dreamcast.RamMod32MB=yes` starten und nach `[ALIGN]` suchen. Fehlt die
   eine Zeile zu `sam_align.cpp` selbst, hat die Prüfung nicht gearbeitet. Jede Stelle wird
   nur einmal gemeldet und nur, wenn das Spiel dort vorbeikommt.
5. Beheben mit `memcpy` oder einem Typ mit `__attribute__((aligned(1), may_alias))`, siehe
   `ULONG_ANY` in `Engine/Base/Types.h`.

Assembler und fertige Bibliotheken prüft der Compiler nicht, davon nur die Funktionen mit
`--wrap`.
