# Atoll Nord

Ein eigener Insel-Shooter für die Dreamcast: Außer Kontrolle geratene Wartungsmaschinen halten fünf Funkmasten besetzt, du holst sie zurück.
Engine, Regeln, Insel, Maschinen, Bilder und Klänge stammen aus diesem Projekt. Texte auf Deutsch und Englisch.

Hast du **Crysis (2007)** oder die Demo für den PC, übernimmt der Importer daraus die **Geländeform und den Wasserstand** der Level.
Auf Wunsch liest er auch **Modelle, Waffenwerte, Skripte und Logik-Graphen** für Atoll Nord.
Aus der **Demo** übernimmt er außerdem die **ganze Mission**: Mit `DEMO=1` steht sie als eigener Punkt im Menü, siehe [Demo-Modus](#demo-modus).

## Warum das kein Port von Crysis ist

Ausgangspunkt war [crymp-client](https://github.com/ccomrade/crymp-client). Der lässt sich nicht portieren:

- Er ist kein vollständiges Spiel. Renderer, 3D-Engine, KI, Animation, Netzwerk und weitere Teile lädt er aus den DLLs von Crytek
  (`Cry3DEngine.dll`, `CryRenderD3D9.dll`, `CryAISystem.dll` …), die es nur als Programme für x86 und Windows gibt.
- Das Repository nennt für seinen aus dem Crysis-SDK abgeleiteten Code keine freie Lizenz. Hier ist deshalb keine Zeile davon enthalten.
- Crysis setzt 1 GB Arbeitsspeicher und Shader voraus, die Dreamcast hat 16 MB und keine Shader.

Der Demo-Modus ist deshalb ein Nachbau: eigener Renderer, eigene Regeln und eine eigene KI, gefüttert mit den Daten deiner Kopie.

## Disc bauen

Mit KallistiOS (`scripts/setup-toolchain.sh`), Python 3, NumPy, Pillow und der Schrift DejaVu Sans:

```sh
make -C atoll                                   # build/atoll/atoll.cdi und gdi/, nur die eigene Insel
make -C atoll GAME="/pfad/zu/Crysis SP Demo"    # dazu das Gelände deiner Level
make -C atoll GAME="…" ONLY=island              # nur ein Level
make -C atoll GAME="/pfad/zur/Demo" DEMO=1      # dazu die Mission der Demo, dauert etwa zwei Minuten
make -C atoll test                              # Importer und Spielregeln auf dem PC
```

```sh
make -C atoll GAME="…" MODELS="crate,*/barrel*.cgf" TOOLS="*/weapons/scar.xml" SCRIPTS="basicentity.lua" LOGIC=graph.xml
python3 atoll/tools/inspect_.py "/pfad/zum/Spiel"   # wie viel davon die Leser verstehen; schreibt nichts
```

`GAME` ist der Ordner des **installierten** Spiels oder eine `level.pak`. Auf eine Disc passen neun Inseln.
**Discs mit fremden Inhalten sind nur für dich**, gib sie nicht weiter. Im Image Creator gibt es das Spiel noch nicht.

Für Stimmen, Klänge und Musik im Demo-Modus braucht der PC `ffmpeg`. Ohne läuft die Mission nur mit Untertiteln.

## Demo-Modus

Auf der Disc liegt die Mission der Einzelspieler-Demo, umgerechnet für die Dreamcast. Im Menü heißt sie „Mission der Demo“.

| | Was aus deiner Demo kommt | Was vereinfacht ist |
|---|---|---|
| Land | Der gespielte Teil der Insel, 2,56 × 2,56 km mit einer Höhe alle 4 m, die Bodenfarben mit 1 m je Punkt | Weiter weg grober, Höhlen nur als Modelle |
| Kulisse | 605 Modelle und rund 450 Texturen an rund 4500 Stellen: Felsen, Hütten, Lager, Kommandoposten, Schiffe, Fahrzeuge | Je Modell höchstens einige hundert Dreiecke, Schiffe bis 3200; was aus vielen Teilen besteht (Sandsäcke, Masten), wird zu einfachen Körpern; Texturen mit 64 oder 128 Punkten Kantenlänge, Bump-Mapping nur an der Waffe in der Hand, sonst ist das Relief in die Textur gerechnet; Schatten nur als dunkler Boden |
| Dschungel | Alle Pflanzenarten an ihren Plätzen; Explosionen reißen sie weg | Entfernte Pflanzen sind Bilder, ab etwa 100 bis 300 m steht ein Bild für alle Bäume auf 16 × 16 m, bis gut 1 km weit; Gras und Farne werden mit dem Abstand dünner; wie weit sie reichen, richtet sich nach der Rechenzeit |
| Tiere | Fischschwärme, Seeschwalben und Krabben an ihren Plätzen | Eigene einfache Bewegung, keine Flügelschläge; man kann sie nicht jagen |
| Figuren | Koreaner und das eigene Team mit Skelett und den Bewegungen des Spiels | Drei Detailstufen mit 1200, 580 und 330 Dreiecken; 17 Knochen, zwei je Punkt, keine Mimik |
| Mission | Der Graph der Mission mit Zielen, Auslösern, Gesprächen, Hinweisen und Speicherpunkten | Knoten ohne Entsprechung bleiben still |
| Filme | Vorspann, Flug in der C-17, Fallschirmsprung und die Szenen im Spiel, mit Kamera, Darstellern, englischen Stimmen und Untertiteln | Bewegungen mit 6 Bildern je Sekunde gespeichert und dazwischen berechnet |
| Bildeffekte | Unschärfe, Bewegungsunschärfe, Körnung, Störung, Frost, Atem, Regen auf dem Visier, Farbe und Helligkeit, ausgelöst vom Graphen der Mission | Unscharfe Bilder werden mit 256 × 192 Punkten berechnet, Tiefenschärfe ist nur ein Dunst |
| Waffen | Vier Waffen mit den Händen des Nanosuits und den Bewegungen des Spiels; Feuermodi, Schalldämpfer, Reflexvisier, Zielfernrohr, Fernvisier, Lampe, Laser und Granatwerfer | Bewegungen mit 6 bis 15 Bildern je Sekunde. Zubehör ist von Anfang an dabei |
| Regeln | Nanosuit mit vier Betriebsarten, Nachtsicht, Fernglas, Radar mit Störsender, Granaten, Nahkampf, Fahrzeuge und Boote, zerstörbare Dinge | Physik nur für lose Gegenstände; das Fernglas markiert Gegner, solange man sie ansieht, danach bleiben sie auf dem Radar |
| Gegner | Plätze, Gruppen, Wege, Werte und Rollen; 22 Arten von Zurufen in den Stimmen der Demo | **Eigene KI nach den Skripten der Demo:** Verdacht, gemeinsame Suche, Deckungswechsel, Umgehen, Handzeichen des Anführers, Granaten nach festen Pausen, Rückkehr auf den Posten. Die Verhaltensbäume der CryEngine laufen nicht selbst, das Verhalten ist also ähnlich, nicht gleich |
| Klang | Stimmen, Schüsse, Einschläge, Schritte je Untergrund, Fahrzeuge, Umgebung | Je Klang nur wenige Varianten, kein Hall |
| Musik | Die Stücke der Mission; der Graph wählt das Thema, die Lage die Stimmung | Wechsel mit kurzer Blende statt im Takt |

Eine andere Mission oder ein anderes Spiel ist nicht vorgesehen: `DEMO=1` ist auf den Level `island` der Demo zugeschnitten und nur damit getestet.

| Steuerung im Demo-Modus | |
|---|---|
| Stick; Y, A, X, B | umsehen; gehen |
| R | schießen, nah am Gegner zuschlagen |
| L | beim Vorwärtsgehen rennen, im Stehen zielen |
| Steuerkreuz hoch | springen |
| Steuerkreuz runter | ducken; halten: hinlegen |
| Steuerkreuz links | benutzen, einsteigen, nehmen, sonst laden; halten und Y: nächste Waffe, A: Feuermodus, A auch: Granatwerfer, X: Kimme/Reflexvisier/Zielfernrohr/Fernvisier, B: Schalldämpfer, L: Lampe/Laser, R: Granatwerfer anbringen |
| Steuerkreuz rechts | Granate; halten und A, B, X oder Y: Panzerung, Stärke, Tarnung, Tempo; halten und L: Nachtsicht, R: Fernglas |
| Mit Fernglas | R: 2-, 4-, 8-fach; L: weglegen. Mit dem Fernvisier zielen und Steuerkreuz hoch: 4- oder 10-fach |
| Start | Pause mit Aufträgen; im Film: weiter (auch A) |

Nach dem Tod geht es am letzten Speicherpunkt weiter. Mit einer Speicherkarte (VMU) bleibt der Stand auch beim Ausschalten
erhalten: Er wird an jedem Speicherpunkt geschrieben und braucht 30 bis 45 Blöcke. Im Menü steht dann „Mission fortsetzen“.
Während „speichert ...“ zu sehen ist, die Konsole nicht ausschalten.

## Welche Versionen der Importer liest

| Spiel | Stand |
|---|---|
| Crysis, Einzelspieler-Demo (2007): `island` und die mitgelieferte Mehrspielerkarte | getestet |
| Crysis 1.0 bis 1.2.1 | dasselbe Format zu erwarten (Gelände-Version 22), nicht getestet |
| Crysis Wars, Crysis Warhead | nicht getestet; Verschlüsseltes oder ein anderes Format lehnt der Importer mit einer Meldung ab |
| Crysis Remastered, Crysis 2 und 3 | nicht vorgesehen |

Geprüft wurde gegen die rohen Höhen des Editors, die der Demo beiliegen: mittlere Abweichung (Median) 2 cm. An Steilklippen ist sie
größer, weil das Spiel selbst dort vergröbert. Große Karten werden verkleinert: `island` misst 8 × 8 km mit einer Höhe alle 8 m statt alle 2 m.
Pflanzen, Masten und Maschinen verteilt Atoll Nord selbst. Höhlen und Tunnel fehlen, weil sie nicht zum Gelände gehören.

## Modelle, Waffen, Skripte und Logik

Jeder Leser nimmt die Formate der CryEngine 2. Atoll Nord nutzt sie selbst: Werkzeuge, Skript und Missionsgraph liegen in `content/`.
Aus einem anderen Spiel kommt nur auf die Disc, was du beim Bauen auswählst.

| | Was gelesen wird | Geprüft an den Dateien der Demo |
|---|---|---|
| Modelle | `.cgf`, `.cga`: Form und je Dreieck eine Farbe aus Material und Textur, auf höchstens 260 Dreiecke vereinfacht; stehen als Kulisse bei den Masten, bis zu 12 Stück | 151 von 151 lesbar (nur ein Teil von `Objects.pak`) |
| Waffen | Item- und Munitions-XML: Feuerrate, Schaden, Magazin, Ladezeit, Streuung, Geschwindigkeit, Schrot; dazu das Modell. Drei passen zu den eigenen dazu | 125 von 125 lesbar, 94 davon schießen; Strahlen, Granaten und Nahkampf fehlen |
| Skripte | Lua 5.1 mit Grenzen für Speicher (3 MB) und Laufzeit, ohne Zugriff auf Dateien | 681 von 716 laden fehlerfrei |
| Logik | `<FlowGraph>`: 21 Knotenarten für Ablauf, Zeit, Rechnen, Merker und Meldungen, dazu 5 eigene | 43 % der 5216 Knoten |

Was das **nicht** heißt:

- **Skripte:** „Laden“ bedeutet, dass die Datei durchläuft und ihre Tabellen anlegt. KI, Physik, Partikel und Oberfläche der CryEngine gibt es
  hier nicht; solche Aufrufe tun nichts. Alle Skripte zusammen passen nicht in den Speicher. Der Demo-Modus kommt ohne die Skripte aus.
- **Logik:** Unbekannte Knoten bleiben still, und was dahinter hängt, passiert nicht. `LOGIC` ersetzt den eigenen Graphen, die Masten
  bleiben das Ziel. Für die Mission der Demo gibt es einen zweiten, größeren Interpreter (`src/story.c`).
- **Waffen:** Die Werte gelten unverändert. Viele machen die Maschinen von Atoll Nord mit einem Treffer kaputt.
- Figuren (`.chr`) und Animationen (`.dba`, `.caf`) liest der Importer nur für den Demo-Modus.

## Steuerung in Atoll Nord

| | |
|---|---|
| Stick | umsehen |
| Y, A, X, B | vor, zurück, links, rechts |
| R, L | schießen, rennen |
| Steuerkreuz hoch, runter | springen, ducken |
| Steuerkreuz links, rechts | laden (bei vollem Magazin oder beim Laden: nächstes Werkzeug), Impuls |
| Start | Pause |

- Bleib an einem Mast stehen, bis er zurückgesetzt ist. Das weckt seine Maschinen; danach fallen sie aus, und du bekommst einen Impuls dazu.
- Der **Impuls** legt alle Maschinen im Umkreis von 24 m für fünf Sekunden lahm, Treffer zählen dann doppelt.
- Leuchtet die Lampe einer Maschine auf, schießt sie gleich. Geduckt sehen sie dich erst aus der Nähe.

## Stand

- Läuft im Emulator Flycast, meist mit 60 Bildern je Sekunde, auch mit dem Gelände der Demo. Flycast misst die Zeit nicht genau wie die Konsole.
- Der Demo-Modus läuft in Flycast mit 30 bis 60 Bildern je Sekunde. Auf der Konsole ist mit weniger zu rechnen.
- Ein unverwundbarer Testläufer hat die Mission auf dem PC zu Fuß von der Landung bis zum Ende geschafft, in knapp 14 Minuten.
  Mit dem Controller durchgespielt hat sie noch niemand, der Schwierigkeitsgrad ist also nicht abgestimmt.
- **Auf einer echten Dreamcast noch nicht getestet**, der Klang wurde nicht angehört, auch die Stimmen nicht.
- Ein Testläufer gewinnt das Spiel auf allen drei Inseln (`tests/sim.c`); die Interpreter prüft `tests/logic.c`,
  den Demo-Modus `tests/demo.c` mit einer kleinen eigenen Mission, beide auch mit beschädigten Dateien.
- Es fehlen Spielstände für Atoll Nord selbst (der Demo-Modus speichert), Vibration und ein Mehrspielermodus.

## Aufbau

| | |
|---|---|
| `src/game.c` | Regeln, Bewegung, Maschinen; läuft auch auf dem PC |
| `src/render.c` | Gelände, Meer, Pflanzen, Maschinen, Schrift |
| `src/flow.c`, `src/script.c` | Logik-Graphen, Lua |
| `src/demo.c`, `src/story.c` | Demo-Modus: Welt, Leute, Regeln; Graph der Mission. Laufen auch auf dem PC |
| `src/stage.c`, `src/mission.c` | Demo-Modus: Bild; Dateien, Controller, Anzeigen, Stimmen |
| `src/ears.c` | Demo-Modus: Klänge und Musik |
| `src/keep.c`, `src/card.c` | Demo-Modus: Spielstand packen; Speicherkarte |
| `content` | eigene Werkzeuge, Skript, Missionsgraph und das, was fremde Skripte vorfinden (`compat.lua`) |
| `src/main.c` | Menü, Anzeigen, Klang, Controller |
| `tools/atoll` | Importer (`cry`), Inseln (`world`), Bilder (`art`), Klänge (`sounds`), Modelle (`cgf`), Waffen (`tools_`), Logik (`flow`), Auswahl (`content`); für den Demo-Modus Zusammenbau (`demo`, `stage`), Graph (`story`), Modelle und Texturen (`shapes`, `small`), Figuren (`figure`, `bodies`), Hände und Waffen (`hands`), Klänge und Musik (`bank`) |

GPL v3. Schrift: DejaVu Sans. Lua 5.1.5, © 1994–2012 Lua.org, PUC-Rio, MIT-Lizenz; `make` lädt es von lua.org und prüft die Prüfsumme.
