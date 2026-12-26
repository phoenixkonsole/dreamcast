# Dullsville Drift

Ein eigenständiges Arcade-Rennspiel für den Sega Dreamcast: Dullsville, die langweiligste
Stadt der Welt, bis du losfährst. Eine offene Insel mit Hügeln und Rampen, Verkehr, Rivalen, Boost und Crashes, gezeichnet im Comic-Stil
(Cel-Shading). Stadt, Autos, Texturen, Geräusche und Musik erzeugt dieses Verzeichnis
selbst; es enthält und benötigt keine Daten anderer Spiele. Die Schrift ist DejaVu Sans.

## Bauen

    source $KOS_BASE/environ.sh      # KallistiOS, siehe ../scripts/setup-toolchain.sh
    make                             # braucht python3 mit numpy und Pillow
    make test                        # Simulation auf dem PC, ohne KallistiOS

Ergebnis in `build/dullsville/`: `dullsville.cdi` zum Brennen auf CD-R (bootet auf Konsolen,
die MIL-CDs starten) und `gdi/disc.gdi` für Emulatoren und Laufwerksersatz.

## Steuerung

| Taste | Funktion |
|---|---|
| Stick / Steuerkreuz links, rechts | Lenken |
| Steuerkreuz hoch, runter | Radio: Sender wechseln |
| R / L | Gas / Bremse, rückwärts |
| A | Boost, sobald die Leiste voll ist |
| B | Handbremse: driften |
| X | Blick zurück |
| Y | Rennen starten (in einer Leuchtsäule) |
| Start | Pause |

Die Leiste füllen: Gegenverkehr, knappes Überholen, Driften, Sprünge, Rammen, Gratiskaffee.

Sprachen: Englisch (Standard), Deutsch, Französisch, umschaltbar im Titelmenü.
Texte: `src/lang.h`.

## Vorspann

Neun bis fünf, Tag 4.015: Ein Angestellter hat genug, verlässt seine Kabine im Großraumbüro, fährt mit dem
Aufzug hinunter und „leiht“ sich statt seines Schrottautos einen der vier Sportwagen vom Vorstand. Welchen,
entscheidet der Spieler. Der Vorspann läuft beim ersten Start von selbst, danach über „Vorspann“ im Titelmenü.
A springt zur nächsten Szene, Start direkt zur Auswahl. Der Menüpunkt „Wagen“ führt ebenfalls auf den Parkplatz.

## Musik und Radio

Ohne Zutun (AUTO-DJ) passt die Musik zum Geschehen: je ein Titel für Titelbild, freie Fahrt, jede Rennart,
Verfolgung durch das Ordnungsamt, Strand und Flughafen, Werkstatt und Ergebnis. Während der Fahrt schalten
Steuerkreuz hoch und runter durch zehn Sender, danach kommt „Radio aus“. Ein Sender bleibt, bis man ihn
wechselt, und jeder Titel läuft dort weiter, wo er aufgehört hat. Die Wahl wird gespeichert.

Eigene Aufnahmen gehören in den Ordner [`music`](music/README.md); für fehlende spielt ein erzeugtes Stück.

## Modi

- **Freie Fahrt**: 40 Becher Gratiskaffee suchen, sieben Leuchtsäulen starten Rennen.
- **Sprint**: gegen fünf Rivalen durch die Tore, jedes Tor gibt Zeit.
- **Jagd**: fünf Rivalen in zwei Minuten rammen.
- **Zeitfahren**: allein gegen die Uhr.
- **Bergrennen**: gegen fünf Rivalen über die Serpentinen von Mount Mild.

## Orte

- **Kanal**: drei Klappbrücken öffnen regelmäßig, dazu Sprungrampen übers Wasser
- **Parkhäuser**: zwei, vier Rampen hoch, vom Dach geht es im Sprung hinunter
- **Mount Mild**: Serpentinen über den Gipfel, darunter ein Tunnel
- **Flughafen**: Landebahn zum Ausfahren, ein Flugzeug startet und landet
- **Werkstätten**: vier Stück (rosa Säulen); Lack und Streifen wählen, voller Boost, das Ordnungsamt verliert die Spur
- **Industrie, Hafen mit Kränen, Wald mit Pisten, Strand, Innenstadt, Altstadt, Parks**

Auf den Straßen stehen geparkte Autos, Baustellen, Pylonen, Schilder, Bänke, Mülleimer und
Hydranten; alles lässt sich umfahren, in beiden Bedeutungen.

**Boost:** zündet mit Knall und Stoßwelle, blaue Flammen bei allen Fahrern, rote Leuchtspuren der Rücklichter.
Driften und starkes Bremsen hinterlassen Reifenspuren.

**Passanten:** Büroleute, Spaziergänger, Jogger und Inlineskater sind unterwegs, manche überqueren die Straße.
Wer jemanden umfährt, bekommt in der freien Fahrt sofort zwei Sterne und einen Spruch oder ein „TOASTY!“ unten rechts;
das Opfer schwebt als Geist davon. Omas öffnen rechtzeitig ihren Regenschirm und fliegen weg.
Das Bild kommt aus `photo/toasty.png` (freigestellt, mit Transparenz). Fehlt es,
erscheint eine Scheibe Toast.

**Ordnungsamt:** Rammen und Sachschaden bringen in der freien Fahrt bis zu fünf Sterne. Außer
Sichtweite verfallen sie, in der Werkstatt sofort. Wer neben einem Dienstwagen steht, zahlt.

Gespeichert wird automatisch auf der VMU in Port A (Sprache, Wagen, Lack, Radio, Punkte, Kaffee, Bestzeiten).

Rennen und Verkehr nutzen die Straßen samt Tunnel und Brücken, das Bergrennen die Serpentinen; Parkhäuser,
Strand, Waldpisten und Landebahn gehören zur freien Fahrt.

## Aufbau

| Datei | Inhalt |
|---|---|
| `src/city.c` | Stadtgenerator, Gelände und Bodenhöhe auf mehreren Ebenen |
| `src/game.c` | Fahren, Verkehr, Rivalen, Crashes, Regeln, Kamera |
| `src/render.c` | PowerVR2: Lichtrampe in drei Stufen, Konturen als umgestülpte Hüllen, Anzeigen |
| `src/intro.c`, `src/intro_draw.h` | Vorspann und Wagenauswahl: Ablauf, Kulissen und Figur |
| `src/main.c` | Start, Controller, Ton, Musik von der CD |
| `tools/make_assets.py` | Texturen, Geräusche |
| `tools/make_music.py` | Musik: Aufnahmen umwandeln, fehlende Stücke erzeugen |
| `tools/make_disc.py` | CDI und GDI |

`make TOUR=1` baut eine Fassung, die alle Orte der Reihe nach zeigt (für Bilder).

