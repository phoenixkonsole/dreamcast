# PureReality

Eine eigene Laufzeit für die Dreamcast, die Inhalte und Blueprint-Bytecode von Spielen mit der Unreal Engine 4
ausführen soll, dazu ein Konverter für den PC. Sie ist allgemein gehalten und nicht für ein bestimmtes Spiel gemacht.
PureReality ist ein unabhängiges Projekt ohne Verbindung zu Epic Games und enthält keinen Code der Unreal Engine.

**Stand: Analyse, Konverter, Interpreter und Darstellung laufen zusammen. Ein Stück eines echten Levels wird umgewandelt und ist auf der
Dreamcast begehbar, mit Bewohnern, Arbeit, Laden und Ausdauer, deren Verhalten Bytecode ist. Diese Logik ist eigens geschrieben; die
vollständige Logik eines fremden Spiels läuft noch nicht. Geprüft im Emulator, noch nicht auf der echten Konsole.**

- Du brauchst deine eigenen Spieldateien. Hier liegen keine, und keine werden geladen.
- Verschlüsselte Pakete werden gemeldet, nicht geöffnet.
- Was ein Spiel in C++ macht, steckt in seinem Programm und nicht in den Daten. Dieser Teil fehlt der Laufzeit.

| Schritt | Inhalt | Stand |
|---|---|---|
| 1 | Pakete lesen, Inhalt und Anteil der Logik zeigen | fertig, Grenzen siehe unten |
| 2 | Interpreter für den Bytecode, zuerst am PC | läuft, viele Funktionen der Engine fehlen noch |
| 3 | Konverter für Modelle, Texturen, Animationen, Töne | läuft mit 4.12, 4.21 und 4.24, Grenzen siehe unten |
| 4 | Laufzeit auf der Dreamcast, Einbau in den Creator | läuft im Emulator, Creator und echte Konsole offen |

## Analyse

Braucht nur Python ab 3.10. Verändert und entpackt nichts.

    python purereality/scan/ue4scan.py ORDNER_DES_SPIELS --json bericht.json

Die Ausgabe zeigt:

- **Contents:** Arten von Inhalten mit Anzahl und Größe
- **Logic as bytecode:** Blueprint-Klassen, Funktionen und Menge des Codes, den ein Interpreter ausführen könnte
- **Logic in C++:** Klassen und Funktionen des Spiels, die die Daten aufrufen, die aber nur im Programm stehen. Sind es viele,
  eignet sich das Spiel schlecht. Wie viel C++ insgesamt im Programm steckt, zeigen die Daten nicht
- **Not read:** was nicht gelesen wurde und warum

### Grenzen

- Liest `.pak` Version 1 bis 11 mit Zlib oder Gzip und lose `.uasset`/`.umap`. Oodle, IoStore (`.utoc`/`.ucas`) und die
  Unreal Engine 5 gehen nicht
- Geprüft an 59 einzelnen echten Paketen und an einem ganzen gepackten Spiel (`.pak` der Unreal Engine 4.12:
  [UE4-SteamVR-Fundamentals](https://github.com/1runeberg/UE4-SteamVR-Fundamentals), MIT). Neuere `.pak` bisher nur an selbst erzeugten

## Interpreter

Führt Funktionen von Blueprint-Klassen am PC aus. Er ist das Vorbild für die spätere Fassung auf der Dreamcast: Er soll
stimmen und nachprüfbar sein, nicht schnell.

    python purereality/vm/bprun.py SPIEL.pak                                Klassen und Funktionen zeigen
    python purereality/vm/bprun.py SPIEL.pak KLASSE FUNKTION --code         eine Funktion zerlegt zeigen
    python purereality/vm/bprun.py SPIEL.pak KLASSE FUNKTION [WERTE] --lenient --time 5

Ohne `--lenient` hält er an, sobald eine Funktion der Engine oder des Spiels fehlt. Mit `--lenient` zählt er sie und
rechnet mit einem leeren Ergebnis weiter.

- **Kann:** Variablen und Startwerte, Schleifen, Sprünge, Aufrufe, Ausgabeparameter, Strukturen, Arrays, Casts, Ereignisse mit
  Empfängern, `Delay`, Timer und die häufigsten Funktionen für Zahlen, Text, Vektoren und Arrays (`vm/natives.py`)
- **Fehlt:** Bild, Ton, Animation und Physik, viele Bibliotheksfunktionen, Startwerte in der
  Kurzform ab 4.25, Interfaces nur ohne Prüfung. `SwitchValue` ist eingebaut, aber nicht eigens getestet
- **Geprüft:** Jede Funktion speichert ihre Länge auf der Disc und im Speicher. Bei allen 428 Funktionen aus echten Paketen
  kommen beide Zahlen genau heraus. Was die Befehle tun, prüfen die Tests an selbst erzeugten Klassen; ein Vergleich mit der
  Unreal Engine selbst steht noch aus

## Spielwelt

`vm/world.py` gibt den Blueprints eine Welt: Actors mit Position und Drehung, Schritte pro Bild, Eingaben, Berührungen und Wände.
Von oben gesehen ist alles ein Kreis oder ein Rechteck, dazu kommt auf Wunsch das Bodenraster eines umgewandelten Levels. Bei Aktionen
unterscheidet sie Drücken und Loslassen nicht.

**Morgenau** ist ein kleines Dorf zum Ausprobieren, mit Uhr, Bewohnern mit Tagesablauf, Gesprächen je nach Zeit und Ort und einem
Botengang. Ihr Verhalten ist Bytecode, geschrieben mit `vm/assembler.py`. Dorf, Figuren und Texte sind eigens erfunden.

    python purereality/demo/morgenau.py                    spielt einen Morgen vor und zeigt die Gespräche
    python purereality/demo/morgenau.py --gif dorf.gif     dasselbe als Bild von oben (braucht Pillow)

## Konverter

    python purereality/convert/convert.py SPIEL check                  versucht alles und sagt, was nicht lesbar ist
    python purereality/convert/convert.py SPIEL list [WORT]            Level, Figuren, Bewegungen, Modelle, Töne
    python purereality/convert/convert.py SPIEL scene SCENE.PRS --level NAME --figure NAME --stand NAME --walk NAME --sound NAME
    python purereality/demo/alltag.py SCENE.PRS WORLD.PRB              Bewohner und Alltag für dieses Level, --play spielt es am PC durch
    make -C purereality/dc play-disc SCENE=/pfad/SCENE.PRS WORLD=/pfad/WORLD.PRB     build/purereality/play/purereality.cdi und gdi/disc.gdi

`SPIEL` ist eine `.pak` oder ein Ordner. Braucht numpy und Pillow, für Töne ffmpeg. `WORLD` kann fehlen, dann laufen nur
Passanten umher. Steuerung: Stick gehen, **B** laufen, **A** ansprechen, **X** essen, **L** und **R** Kamera, **Y** Messwerte. Was aus einem fremden Spiel umgewandelt wurde, bleibt bei dir: Weitergeben darfst du es
nur, wenn die Lizenz des Spiels es erlaubt.

- **Texturen:** DXT1, DXT3, DXT5, BC4, BC5, BGRA und Graustufen. Sie werden quadratisch, höchstens 256 Punkte groß und bekommen Mipmaps
- **Modelle:** alle Detailstufen, genommen wird die erste mit höchstens `--triangles` Dreiecken
- **Figuren:** Punkte mit bis zu vier Knochen, Skelett, Bewegungen mit Zwischenbildern
- **Töne:** OGG, wird zu ADPCM mit einem Kanal, höchstens 65472 Werte lang (3 Sekunden bei 22050 Hz)
- **Level:** aufgestellte Modelle mit Lage und Material, auch viele gleiche in einem Actor, Landschaften, eine Sonne, der Startpunkt und
  ein Raster, auf dem man gehen kann

Ganze Level sind zu groß. `--level NAME --at X,Y,Z --radius METER` nimmt einen Ausschnitt. `--figure FIGUR,STEHEN,GEHEN` geht mehrmals,
`--triangles` und `--figure-triangles` begrenzen die Modelle. Zu feine Modelle vereinfacht `convert/shrink.py`, für die Ferne noch stärker.

Grenzen:

- **Materialien:** Berechnete Farben sind in Shader übersetzt und stehen nicht in den Daten. Solche Flächen werden grau und gemeldet.
  `--instead MATERIAL=RRGGBB` oder `--instead MATERIAL=TEXTUR` ersetzt sie von Hand
- **Versionen:** Gelesen wurden ein ganzes Spiel mit 4.12 und zwei Ausgaben des Fahrsimulators [CARLA](https://github.com/carla-simulator/carla):
  0.9.5 (4.21, `.pak`, 2630 Texturen, 6138 Modelle, 28 Figuren) und 0.9.9.4 (4.24, lose Dateien, 2573 Texturen, 4591 Modelle, 32 Figuren).
  Nicht lesbar waren dort nur 1 und 2 Hilfstexturen im Format PF_FloatRGBA. 4.25 bis 4.27 sind ungeprüft
- **Fehlt:** Partikel, Lichtkarten, Musik, Zwischensequenzen, Bewegungen in den anderen Formen als „VariableKeyLerp mit Float96NoW“
- **Aussehen:** Vereinfachte Modelle verlieren Einzelheiten, Gesichter wirken von nahem grob, in der Ferne tauchen Dinge sichtbar auf
- **Gemessen in Flycast:** vier Ausschnitte mit 70 m Umkreis aus drei Städten, je 2,5 bis 4 MB, sechs Personen: im Mittel 33 bis 41 Bilder pro
  Sekunde, im schlechtesten Abschnitt 25, bis zu 44000 Eckpunkte. Der Interpreter braucht 0,8 ms je Bild. Wird es zu viel,
  verringert die Darstellung die Sichtweite von selbst

CARLA dient nur zum Testen und liegt nicht hier. Sein Code steht unter MIT, seine Inhalte unter CC-BY: Wer Bilder oder Umgewandeltes
weitergibt, muss CARLA nennen.

## Alltag

`demo/alltag.py` setzt in ein beliebiges umgewandeltes Level fünf Bewohner und sucht ihnen auf dem Raster passende Plätze. Morgens gibt es
ein Paket zum Ausliefern, dafür Münzen, im Laden Brot, und Essen bringt die Kraft zurück, die beim Laufen sinkt. Am nächsten Tag beginnt
es von vorn. Himmel und Licht folgen der Uhr. Figuren und Texte sind eigens erfunden.

## Was Spiele zum Erkunden brauchen

Aus Testberichten zu Shenmue III gesammelt, als Liste allgemeiner Fähigkeiten der Laufzeit. Figuren, Texte und Abläufe des Spiels gehören nicht
hierher.

| Fähigkeit | Stand |
|---|---|
| Umherlaufen, Kamera, Ansprechen auf Knopfdruck, Tag und Nacht | läuft, auch in umgewandelten Leveln |
| Bewohner, die Auskunft geben und zu anderen schicken | läuft in Morgenau, einfach |
| Geld, Läden, Tausch | läuft in Alltag, ein Gegenstand zur Zeit |
| Tabellen für Gegenstände, Inventar | offen |
| Arbeit gegen Lohn, jeden Tag neu | läuft in Alltag als Botengang |
| Übungen als kleine Spiele, Fertigkeiten mit Stufen | offen |
| Ausdauer, die beim Laufen sinkt und durch Essen steigt | läuft in Alltag |
| Kampf mit fünf Tasten, Blocken und Übungsstufen | offen |
| Kurze Tastenfolgen, die bei einem Fehler neu beginnen | offen |
| Schubladen und Gegenstände untersuchen, Sammeln | offen |
| Zwischensequenzen mit Kamera, Sprache und Untertitel | offen |

Shenmue III selbst: Nach einem [Beitrag im GOG-Forum](https://www.gog.com/forum/shenmue_iii/guide_how_to_create_mods_for_shenmue_3) nutzt es
die Version 4.20, und Werkzeuge verlangen für seine Archive einen AES-Schlüssel. Verschlüsselte Archive öffnet PureReality nicht.

## Dreamcast

`vm/bundle.py` löst Klassen, Namen und Bytecode am PC auf und schreibt alles in eine kleine Datei. `dc/pr.c` führt sie aus, in einfachem
C für die Konsole und für Tests am PC. `dc/main.c` zeigt Morgenau in 3D, `dc/play.c` umgewandelte Level (`scene.c` liest, `stage.c` zeichnet). Was der Interpreter in C nicht kann, lehnt `bundle.py` mit
einer Meldung ab.

    source $KOS_BASE/environ.sh
    make -C purereality/dc disc             build/purereality/purereality.elf, purereality.cdi und gdi/disc.gdi
    make -C purereality/dc PILOT=1          spielt von selbst, für Bilder und Messungen
    python purereality/dc/tests/shots.py build/purereality-pilot/purereality.elf bilder/

Steuerung in Morgenau: Stick oder Steuerkreuz laufen, **A** ansprechen, **L** und **R** Kamera drehen, **X** halten lässt die Zeit schneller vergehen.

- **Geprüft:** Die Programme aus den Tests ein ganzer Morgen im Dorf und der Alltag auf unebenem Boden ergeben in C und in Python dasselbe (`vm/tests/test_dc.py`)
- **Morgenau in Flycast:** 60 Bilder pro Sekunde, 0,4 ms je Bild für den Interpreter, 3,2 ms für die Figuren, 8 bis 10 ms für das Zeichnen,
  rund 100 KB vom Heap. Der Emulator bildet Speicherzugriffe nicht genau nach, die Konsole wird langsamer sein
- **Fehlt in Morgenau:** Ton, Speichern, umgewandelte Modelle und Animationen, Actors während des Spiels erzeugen, deutsche Texte

Die Texturen stammen aus `spaltzeit/art` (CC0, siehe `spaltzeit/CREDITS.md`).

Tests: `python -m pytest purereality/scan/tests purereality/vm/tests purereality/convert/tests`. Mit `PUREREALITY_GAME=spiel.pak` wird auch jeder
Inhalt eines ganzen Spiels gelesen.
