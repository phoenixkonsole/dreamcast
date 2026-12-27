# Atoll Nord

Ein eigener Insel-Shooter für die Dreamcast: Außer Kontrolle geratene Wartungsmaschinen halten fünf Funkmasten besetzt, du holst sie zurück.
Engine, Regeln, Insel, Maschinen, Bilder und Klänge stammen aus diesem Projekt. Texte auf Deutsch und Englisch.

Hast du **Crysis (2007)** oder die Demo für den PC, übernimmt der Importer daraus die **Geländeform und den Wasserstand** der Level.
Auf Wunsch liest er auch **Modelle, Waffenwerte, Skripte und Logik-Graphen**. Damit spielst du weiter Atoll Nord, nicht Crysis.

## Warum das kein Port von Crysis ist

Ausgangspunkt war [crymp-client](https://github.com/ccomrade/crymp-client). Der lässt sich nicht portieren:

- Er ist kein vollständiges Spiel. Renderer, 3D-Engine, KI, Animation, Netzwerk und weitere Teile lädt er aus den DLLs von Crytek
  (`Cry3DEngine.dll`, `CryRenderD3D9.dll`, `CryAISystem.dll` …), die es nur als Programme für x86 und Windows gibt.
- Das Repository nennt für seinen aus dem Crysis-SDK abgeleiteten Code keine freie Lizenz. Hier ist deshalb keine Zeile davon enthalten.
- Crysis setzt 1 GB Arbeitsspeicher und Shader voraus, die Dreamcast hat 16 MB und keine Shader.

Figuren mit Skelett, Fahrzeuge, KI, Handlung, Musik und Mehrspielermodus von Crysis fehlen, und das bleibt so.

## Disc bauen

Mit KallistiOS (`scripts/setup-toolchain.sh`), Python 3, NumPy, Pillow und der Schrift DejaVu Sans:

```sh
make -C atoll                                   # build/atoll/atoll.cdi und gdi/, nur die eigene Insel
make -C atoll GAME="/pfad/zu/Crysis SP Demo"    # dazu das Gelände deiner Level
make -C atoll GAME="…" ONLY=island              # nur ein Level
make -C atoll test                              # Importer und Spielregeln auf dem PC
```

```sh
make -C atoll GAME="…" MODELS="crate,*/barrel*.cgf" TOOLS="*/weapons/scar.xml" SCRIPTS="basicentity.lua" LOGIC=graph.xml
python3 atoll/tools/inspect_.py "/pfad/zum/Spiel"   # wie viel davon die Leser verstehen; schreibt nichts
```

`GAME` ist der Ordner des **installierten** Spiels oder eine `level.pak`. Auf eine Disc passen neun Inseln.
**Discs mit fremden Inhalten sind nur für dich**, gib sie nicht weiter. Im Image Creator gibt es das Spiel noch nicht.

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
  hier nicht; solche Aufrufe tun nichts. Ein Gegner von Crysis verhält sich also nicht wie dort. Alle Skripte zusammen passen nicht in den Speicher.
- **Logik:** Unbekannte Knoten (vor allem KI und Auslöser im Gelände) bleiben still, und was dahinter hängt, passiert nicht.
  Die Missionen von Crysis laufen deshalb nicht. `LOGIC` ersetzt den eigenen Graphen, die Masten bleiben das Ziel.
- **Waffen:** Die Werte gelten unverändert. Viele machen die Maschinen von Atoll Nord mit einem Treffer kaputt.
- Figuren (`.chr`) und Animationen liest der Importer nicht.

## Steuerung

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
- **Auf einer echten Dreamcast noch nicht getestet**, der Klang wurde nicht angehört.
- Ein Testläufer gewinnt das Spiel auf allen drei Inseln (`tests/sim.c`); die Interpreter prüft `tests/logic.c`, auch mit beschädigten Dateien.
- Es fehlen Spielstände, Vibration und ein Mehrspielermodus.

## Aufbau

| | |
|---|---|
| `src/game.c` | Regeln, Bewegung, Maschinen; läuft auch auf dem PC |
| `src/render.c` | Gelände, Meer, Pflanzen, Maschinen, Schrift |
| `src/flow.c`, `src/script.c` | Logik-Graphen, Lua |
| `content` | eigene Werkzeuge, Skript, Missionsgraph und das, was fremde Skripte vorfinden (`compat.lua`) |
| `src/main.c` | Menü, Anzeigen, Klang, Controller |
| `tools/atoll` | Importer (`cry`), Inseln (`world`), Bilder (`art`), Klänge (`sounds`), Modelle (`cgf`), Waffen (`tools_`), Logik (`flow`), Auswahl (`content`) |

GPL v3. Schrift: DejaVu Sans. Lua 5.1.5, © 1994–2012 Lua.org, PUC-Rio, MIT-Lizenz; `make` lädt es von lua.org und prüft die Prüfsumme.
