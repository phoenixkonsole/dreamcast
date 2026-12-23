# The Dark Mod auf dem Dreamcast

The Dark Mod 2.0 ist ein eigenständiges Schleichspiel auf Basis der Engine von
Doom 3. Der Branch `the-dark-mod-dc` enthält seine Spiellogik in
`engine/tdm` und dieselbe Dreamcast-Engine wie der Doom-Port.

> **Keine Spieldaten enthalten.** The Dark Mod gibt es kostenlos auf
> [thedarkmod.com](https://www.thedarkmod.com). Seine Daten stehen unter
> CC BY-NC-SA 3.0, einzelne Texturen und die Missionen haben eigene
> Bedingungen. Fertige Images daher nicht weitergeben.

**Status:** Beide Missionen, die der Version 2.0 beiliegen, starten im Emulator
Flycast und laufen durch alle Kartenteile: „Training Mission“ (17) und „Tears of
Saint Lucia“ (18). Durchgespielt hat sie noch niemand, auf echter Hardware lief
noch nichts.

## Image erstellen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md): Ordner
mit `tdm_base01.pk4` wählen, eine Mission auswählen, „Image erstellen“. Das
dauert je Mission etwa fünf Minuten auf vier Kernen. Jede Mission bekommt ein
eigenes Image (GDI, oder CDI mit rund 630 MB für eine 80-Minuten-CD-R).

```sh
python tools/gdicreator/gdicreator.py DARKMOD ZIEL --maps training_mission
```

Weitere Missionen nimmt der Creator mit **Mission hinzufügen …** auf, in der
Kommandozeile mit `--mission DATEI.pk4`. Der Spielordner bleibt unverändert.
Es gibt sie auf [thedarkmod.com](https://www.thedarkmod.com/missions/), oft
für neuere Versionen als 2.0. Dann warnt der Creator, ebenso bei offenen
Gebieten, die zu groß für den Speicher sind.

Damit getestet, Stand Dezember 2026:

| Mission | Ergebnis in Flycast |
|---|---|
| In a Time of Need | startet, alle 8 Kartenteile zweimal durchlaufen |
| The Builder Roads | startet, alle 13 Kartenteile zweimal durchlaufen |
| Window of Opportunity (verlangt 2.06) | startet nicht, der Speicher reicht nicht |

## Steuerung

| Taste | Funktion |
|---|---|
| Stick | Umsehen |
| Y, A, X, B | Gehen (Y zweimal: rennen) |
| R | Angreifen, werfen |
| L | Antippen: springen, klettern. Halten: schleichen |
| Steuerkreuz oben | Benutzen, nehmen, öffnen |
| Steuerkreuz unten | Ducken |
| Steuerkreuz links, rechts | Lehnen |
| L + links, rechts | Gegenstand wählen |
| L + oben | Gegenstand benutzen |
| L + unten | Nächste Waffe |
| Start | Menü, Missionsziele, Speichern |

Tastatur und Maus gehen ebenfalls. Gespeichert wird auf einer VMU, ein
Spielstand je Speicherkarte.

## Was anders ist als auf dem PC

- Karten laden in Teilen. Ein Wechsel dauert im Emulator 3 bis 11 Sekunden.
- Licht ist in die Karte eingerechnet. Eine gelöschte Fackel macht den
  Spieler schwerer sichtbar, die Wände bleiben aber hell.
- Modelle, Kollisionskörper und Texturen sind vereinfacht, reine Dekoration ist
  Teil der Karte.

## Von Hand bauen

Braucht KallistiOS und die Vorbereitung aus der [README](../README.md).
`DATEN` enthält die pk4-Dateien von The Dark Mod und der Mission.

```sh
make -C dc GAME=tdm flycast
make -C dc GAME=tdm analysis
cd tools/d3dc
python3 convert.py textures DATEN TEX
python3 convert.py scripts  DATEN AUS --engine ../../build/tdm-analysis/doom3-analysis
python3 convert.py engine   DATEN AUS --statics --maps training_mission --segment-mb 1.4
python3 convert.py render   DATEN TEX AUS --statics --map training_mission
python3 convert.py sounds   DATEN AUS
python3 convert.py lean     DATEN tdm_dc.pk4
cd ../..
scripts/make-test-disc.sh --map training_mission --tdm --menu --overlay AUS tdm_dc.pk4 out/tdm
```

`scripts` muss vor `engine` und `render` laufen, beide müssen `--statics`
bekommen. Die Dateien des Creators erneuert `make -C dc GAME=tdm creator`.

## Offen

- Missionen ganz durchspielen, echte Hardware
- Gelöschte Lichter sollten auch das eingerechnete Licht ändern
- Himmel fehlt (schwarz), Lichter an beweglichen Dingen beleuchten nichts
- Einige Klänge fehlen, zum Beispiel Kleiderrascheln und Schritte auf Teppich.
  Den Ton hat noch niemand abgehört
- KI hört nicht durch Portale zwischen Kartenteilen
- Missionen neuerer Versionen als 2.0
- Gras ist auf 300 Büschel je Fläche begrenzt
