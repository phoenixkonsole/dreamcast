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
| Y | Rennkarte öffnen; in einer Leuchtsäule: dieses Rennen starten |
| Start | Pause |

Die Belegung steht auch im Spiel unter „Steuerung“ (Titelmenü und Pause). Dort lassen sich Gas und Bremse auf A und X
legen, etwa für einen Arcade-Stick ohne Schultertasten: Boost liegt dann auf R, der Blick zurück auf L. Auch die Lenkung
ist einstellbar: normal, sanft oder flott. Alle Menüs gehen mit dem Steuerkreuz, A und B; im Mehrspieler bedient sie
jeder, und die Controller dürfen in beliebigen Anschlüssen stecken.

Im Drag Race: A schaltet hoch (die Nadel im grünen Bereich gibt Schub), links und rechts wechseln die Spur, X zündet
den Boost. Wer die Nadel zu lange im Roten lässt, verliert den Motor. Schon im Countdown zählt die richtige Drehzahl.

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
Steuerkreuz hoch und runter durch 14 Sender, danach kommt „Radio aus“. Ein Sender bleibt, bis man ihn
wechselt, und jeder Titel läuft dort weiter, wo er aufgehört hat. Die Wahl wird gespeichert.

Eigene Aufnahmen gehören in den Ordner [`music`](music/README.md); für fehlende spielt ein erzeugtes Stück.

Alle Motoren in der Nähe sind zu hören, dazu Sirenen, Zusammenstöße, Boost und Hydranten: von links oder rechts, je nachdem,
wo sie sind, und leiser mit der Entfernung. Bei 3 und 4 Spielern kommt der Ton aus der Richtung des eigenen Bildfelds.

## Seltsame Ereignisse

In der freien Fahrt eines einzelnen Spielers passiert nach 45 Sekunden das erste, danach alle 40 bis 70 Sekunden das
nächste. X auf der Rennkarte löst sofort eins aus.

| Ereignis | Aufgabe |
|---|---|
| Besuch von oben | Untertassen saugen Passanten auf. Durch den Lichtstrahl fahren, bis fünf abgestürzt sind |
| Der Kanalmolch | Haushoch, zertritt Autos und spuckt Kanalwasser. Fünfmal mit über 90 km/h gegen die Zehen fahren |
| Das Bürofaultier | Hängt am Hochhaus und wirft Aktenschränke auf die roten Kreise. Zwölf ausweichen |
| Zombie-Pandemie | Horden beißen Passanten, die dann mitlaufen. 30 umfahren, ohne Sterne. Wer stehen bleibt, wird gefressen |

## Rennkarte und Rennarten

Die Karte zeigt 28 feste Rennen mit Strecke, Schwierigkeit, Rekord und Medaille. A startet, Y setzt einen Wegweiser
zum Startpunkt, B geht zurück. Gold, Silber und Bronze werden gespeichert.

| Art | Anzahl | Medaillen |
|---|---|---|
| Sprint und Rundkurs | 9 | Platz 1 bis 3 gegen fünf Rivalen, jedes Tor gibt Zeit |
| Drift | 4 | 16000, 9000, 4000 Punkte; Tore erhöhen den Faktor bis x8, ein Aufprall löscht die laufende Kette |
| Drag Race | 4 | Platz 1 bis 3, sechs Gänge, vier Spuren mit Verkehr |
| Takedown | 3 | 8, 5, 3 Rivalen rammen; jeder bringt acht Sekunden, nach vier eigenen Totalschäden ist Schluss |
| Zeitfahren | 2 | nach der Restzeit |
| Bergrennen | 2 | Platz 1 bis 3 über Mount Mild |
| Stuntrennen | 4 | Platz 1 bis 3 über Rampen und durch Loopings; zu langsam im Looping heißt Absturz |

In der **freien Fahrt** markieren farbige Leuchtsäulen dieselben Rennen, dazu gibt es 40 Becher Gratiskaffee.
Crashes und Takedowns laufen allein in Zeitlupe mit eigener Kamera.

## Mehrspieler

Zwei bis vier Spieler an einer Konsole, jeder mit eigenem Controller und eigenem Bild. In der Lobby steigt man mit A ein,
wählt links und rechts den Wagen, hoch und runter den Lack; Spieler 1 öffnet mit Start die Karte. Alle Rennarten sind
möglich, freie Plätze im Feld füllen Rivalen. Nach dem ersten im Ziel haben die anderen 30 Sekunden.

## Tag und Nacht

Ein Tag dauert 200 Sekunden, die Dämmerung beginnt wenige Sekunden nach dem Start der freien Fahrt. Nachts leuchten
Fenster, Schaufenster, Neonröhren an den Häusern, Laternen, Ampeln und Scheinwerfer; Spieler und Rivalen haben Neonlicht
unter dem Wagen. Rennen haben eine feste Startzeit, die meisten sind nachts.

## Orte

- **Kanal**: drei Klappbrücken öffnen regelmäßig, dazu Sprungrampen übers Wasser
- **Parkhäuser**: zwei, vier Rampen hoch, vom Dach geht es im Sprung hinunter
- **Mount Mild**: Serpentinen über den Gipfel, darunter ein Tunnel
- **Flughafen**: Landebahn zum Ausfahren, ein Flugzeug startet und landet
- **Werkstätten**: vier Stück (rosa Säulen); Lack, Streifen und Neonfarbe wählen, voller Boost, das Ordnungsamt verliert die Spur
- **Industrie, Hafen mit Kränen, Wald mit Pisten, Strand, Innenstadt, Altstadt, Parks**

Auf den Straßen stehen geparkte Autos, Baustellen, Pylonen, Schilder, Bänke, Mülleimer und
Hydranten; alles lässt sich umfahren, in beiden Bedeutungen. Im Verkehr fahren auch Lastwagen, Tanklaster und eine Feuerwehr,
die mit Blaulicht über rote Ampeln fährt.

**Boost:** zündet mit Knall und Stoßwelle, blaue Flammen bei allen Fahrern, Leuchtspuren der Rücklichter, nachts in der Neonfarbe.
Driften und starkes Bremsen hinterlassen Reifenspuren.

**Passanten:** Büroleute, Spaziergänger, Jogger und Inlineskater sind unterwegs, manche überqueren die Straße.
Wer jemanden umfährt, bekommt in der freien Fahrt sofort zwei Sterne und einen Spruch oder ein „TOASTY!“ unten rechts;
das Opfer schwebt als Geist davon. Omas öffnen rechtzeitig ihren Regenschirm und fliegen weg.
Das Bild kommt aus `photo/toasty.png` (freigestellt, mit Transparenz). Fehlt es,
erscheint eine Scheibe Toast.

**Ordnungsamt:** Rammen und Sachschaden bringen in der freien Fahrt bis zu fünf Sterne. Außer
Sichtweite verfallen sie, in der Werkstatt sofort. Wer neben einem Dienstwagen steht, zahlt.

Gespeichert wird automatisch auf der VMU in Port A (Sprache, Wagen, Lack, Radio, Neon, Punkte, Kaffee, Rekorde, Medaillen).
Spielstände der Fassung vor der Rennkarte werden übernommen, ihre Bestzeiten nicht.

Rennen und Verkehr nutzen die Straßen samt Tunnel und Brücken, das Bergrennen die Serpentinen; Parkhäuser,
Strand, Waldpisten und Landebahn gehören zur freien Fahrt.

## Aufbau

| Datei | Inhalt |
|---|---|
| `src/city.c` | Stadtgenerator, Gelände und Bodenhöhe auf mehreren Ebenen |
| `src/game.c` | Fahren, Verkehr, Rivalen, Crashes, Regeln, Kamera |
| `src/weird.h`, `src/weird_draw.h` | Seltsame Ereignisse: Verhalten und Aussehen, dazu was man von anderen hört |
| `src/render.c` | PowerVR2: Lichtrampe in drei Stufen, Konturen als umgestülpte Hüllen, Anzeigen |
| `src/intro.c`, `src/intro_draw.h` | Vorspann und Wagenauswahl: Ablauf, Kulissen und Figur |
| `src/main.c` | Start, Controller, Ton, Musik von der CD |
| `tools/make_assets.py` | Texturen, Geräusche |
| `tools/make_music.py` | Musik: Aufnahmen umwandeln, fehlende Stücke erzeugen |
| `tools/make_disc.py` | CDI und GDI |

`make TOUR=1` baut eine Fassung, die alle Orte der Reihe nach zeigt (für Bilder), `make TOUR=1 LAPS=1` misst dabei die Zeit
der einzelnen Schritte eines Bildes.

`make ALIGN=1` (auch mit `TOUR=1`) meldet Zugriffe auf krumme Adressen, an denen nur die echte Konsole stehen bleibt,
siehe `src/align.cpp`. Im Protokoll muss eine Zeile zu `align.cpp` selbst stehen, sonst hat die Prüfung nicht gearbeitet.

