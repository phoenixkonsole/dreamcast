# PureReality

Eine eigene Laufzeit für die Dreamcast, die Inhalte und Blueprint-Bytecode von Spielen mit der Unreal Engine 4
ausführen soll, dazu ein Konverter für den PC. Sie ist allgemein gehalten und nicht für ein bestimmtes Spiel gemacht.
PureReality ist ein unabhängiges Projekt ohne Verbindung zu Epic Games und enthält keinen Code der Unreal Engine.

**Stand: Analysewerkzeug, Interpreter und Spielwelt laufen am PC. Interpreter und Spielwelt laufen auch auf der Dreamcast, mit dem Dorf
Morgenau als Probe. Ein Konverter holt Level, Modelle, Texturen, Figuren, Bewegungen und Töne aus einem echten Spiel, ein Betrachter
zeigt sie auf der Dreamcast. Logik und umgewandelte Inhalte laufen noch getrennt. Geprüft im Emulator, noch nicht auf der echten Konsole.**

- Du brauchst deine eigenen Spieldateien. Hier liegen keine, und keine werden geladen.
- Verschlüsselte Pakete werden gemeldet, nicht geöffnet.
- Was ein Spiel in C++ macht, steckt in seinem Programm und nicht in den Daten. Dieser Teil fehlt der Laufzeit.

| Schritt | Inhalt | Stand |
|---|---|---|
| 1 | Pakete lesen, Inhalt und Anteil der Logik zeigen | fertig, Grenzen siehe unten |
| 2 | Interpreter für den Bytecode, zuerst am PC | läuft, viele Funktionen der Engine fehlen noch |
| 3 | Konverter für Modelle, Texturen, Animationen, Töne | läuft mit der Unreal Engine 4.12, neuere nur zum Teil |
| 4 | Laufzeit auf der Dreamcast, Einbau in den Creator | Probe mit Morgenau läuft im Emulator, Creator offen |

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
Von oben gesehen ist alles ein Kreis oder ein Rechteck. Echte Level-Dateien lädt sie noch nicht, und bei Aktionen
unterscheidet sie Drücken und Loslassen nicht.

**Morgenau** ist ein kleines Dorf zum Ausprobieren, mit Uhr, Bewohnern mit Tagesablauf, Gesprächen je nach Zeit und Ort und einem
Botengang. Ihr Verhalten ist Bytecode, geschrieben mit `vm/assembler.py`. Dorf, Figuren und Texte sind eigens erfunden.

    python purereality/demo/morgenau.py                    spielt einen Morgen vor und zeigt die Gespräche
    python purereality/demo/morgenau.py --gif dorf.gif     dasselbe als Bild von oben (braucht Pillow)

## Konverter

    python purereality/convert/convert.py SPIEL check                  versucht alles und sagt, was nicht lesbar ist
    python purereality/convert/convert.py SPIEL list [WORT]            Level, Figuren, Bewegungen, Modelle, Töne
    python purereality/convert/convert.py SPIEL scene SCENE.PRS --level NAME --figure NAME --stand NAME --walk NAME --sound NAME
    make -C purereality/dc view-disc SCENE=/pfad/SCENE.PRS              build/purereality/view/purereality.cdi und gdi/disc.gdi

`SPIEL` ist eine `.pak` oder ein Ordner. Braucht numpy und Pillow, für Töne ffmpeg. Im Betrachter läuft die Figur mit dem Stick, **L** und
**R** drehen die Kamera, **A** und **B** spielen die ersten zwei Töne. Was aus einem fremden Spiel umgewandelt wurde, bleibt bei dir: Weitergeben darfst du es
nur, wenn die Lizenz des Spiels es erlaubt.

- **Texturen:** DXT1, DXT3, DXT5, BC4, BC5, BGRA und Graustufen. Sie werden quadratisch, höchstens 256 Punkte groß und bekommen Mipmaps
- **Modelle:** alle Detailstufen, genommen wird die erste mit höchstens `--triangles` Dreiecken
- **Figuren:** Punkte mit bis zu vier Knochen, Skelett, Bewegungen mit Zwischenbildern
- **Töne:** OGG, wird zu ADPCM mit einem Kanal, höchstens 65472 Werte lang (3 Sekunden bei 22050 Hz)
- **Level:** aufgestellte Modelle mit Lage und Material, eine Sonne, der Startpunkt

Grenzen:

- **Materialien:** Berechnete Farben sind in Shader übersetzt und stehen nicht in den Daten. Solche Flächen werden grau und gemeldet.
  `--instead MATERIAL=RRGGBB` oder `--instead MATERIAL=TEXTUR` ersetzt sie von Hand
- **Versionen:** Alles aus einem gepackten Spiel mit 4.12 gelesen (79 Texturen, 31 Modelle, eine Figur, zwei Bewegungen, zwei Töne). Dazu
  17 Modelle in der ab 4.19 üblichen Form und eine Figur aus einem weiteren Spiel. Texturen, Bewegungen und Figuren ab 4.19 sind an echten
  Daten ungeprüft
- **Fehlt:** Landschaften, viele gleiche Modelle in einem Actor, Partikel, Lichtkarten, Kollision, Musik, Zwischensequenzen, Bewegungen in
  den anderen Formen als „VariableKeyLerp mit Float96NoW“
- **Betrachter:** 60 Bilder pro Sekunde in Flycast mit bis zu 11900 Eckpunkten, 4 ms je Bild für die Figur mit 3922 Punkten

## Was Spiele zum Erkunden brauchen

Aus Testberichten zu Shenmue III gesammelt, als Liste allgemeiner Fähigkeiten der Laufzeit. Figuren, Texte und Abläufe des Spiels gehören nicht
hierher.

| Fähigkeit | Stand |
|---|---|
| Umherlaufen, Kamera, Ansprechen auf Knopfdruck, Tag und Nacht | läuft in Morgenau |
| Bewohner, die Auskunft geben und zu anderen schicken | läuft in Morgenau, einfach |
| Geld, Läden, Tausch, Tabellen für Gegenstände und Inventar | offen |
| Arbeiten und Übungen als kleine Spiele, Fertigkeiten mit Stufen | offen |
| Ausdauer, die beim Laufen sinkt und durch Essen steigt | offen |
| Kampf mit fünf Tasten, Blocken und Übungsstufen | offen |
| Kurze Tastenfolgen, die bei einem Fehler neu beginnen | offen |
| Schubladen und Gegenstände untersuchen, Sammeln | offen |
| Zwischensequenzen mit Kamera, Sprache und Untertitel | offen |

Shenmue III selbst: Nach einem [Beitrag im GOG-Forum](https://www.gog.com/forum/shenmue_iii/guide_how_to_create_mods_for_shenmue_3) nutzt es
die Version 4.20, und Werkzeuge verlangen für seine Archive einen AES-Schlüssel. Verschlüsselte Archive öffnet PureReality nicht.

## Dreamcast

`vm/bundle.py` löst Klassen, Namen und Bytecode am PC auf und schreibt alles in eine kleine Datei. `dc/pr.c` führt sie aus, in einfachem
C für die Konsole und für Tests am PC. `dc/main.c` zeigt Morgenau in 3D. Was der Interpreter in C nicht kann, lehnt `bundle.py` mit
einer Meldung ab.

    source $KOS_BASE/environ.sh
    make -C purereality/dc disc             build/purereality/purereality.elf, purereality.cdi und gdi/disc.gdi
    make -C purereality/dc PILOT=1          spielt von selbst, für Bilder und Messungen
    python purereality/dc/tests/shots.py build/purereality-pilot/purereality.elf bilder/

Steuerung: Stick oder Steuerkreuz laufen, **A** ansprechen, **L** und **R** Kamera drehen, **X** halten lässt die Zeit schneller vergehen.

- **Geprüft:** Die Programme aus den Tests und ein ganzer Morgen im Dorf ergeben in C und in Python dasselbe (`vm/tests/test_dc.py`)
- **Gemessen in Flycast:** 60 Bilder pro Sekunde, 0,4 ms je Bild für den Interpreter, 3,2 ms für die Figuren, 8 bis 10 ms für das Zeichnen,
  rund 100 KB vom Heap. Der Emulator bildet Speicherzugriffe nicht genau nach, die Konsole wird langsamer sein
- **Fehlt in Morgenau:** Ton, Speichern, umgewandelte Modelle und Animationen, Actors während des Spiels erzeugen, deutsche Texte

Die Texturen stammen aus `spaltzeit/art` (CC0, siehe `spaltzeit/CREDITS.md`).

Tests: `python -m pytest purereality/scan/tests purereality/vm/tests purereality/convert/tests`. Mit `PUREREALITY_GAME=spiel.pak` wird auch jeder
Inhalt eines ganzen Spiels gelesen.
