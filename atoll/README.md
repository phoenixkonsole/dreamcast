# Atoll Nord

Ein eigener Insel-Shooter für die Dreamcast: Außer Kontrolle geratene Wartungsmaschinen halten fünf Funkmasten besetzt, du holst sie zurück.
Engine, Regeln, Insel, Maschinen, Bilder und Klänge stammen aus diesem Projekt. Texte auf Deutsch und Englisch.

Hast du **Crysis (2007)** oder die Demo für den PC, übernimmt der Importer daraus die **Geländeform und den Wasserstand** der Level.
Darauf spielst du Atoll Nord, nicht Crysis.

## Warum das kein Port von Crysis ist

Ausgangspunkt war [crymp-client](https://github.com/ccomrade/crymp-client). Der lässt sich nicht portieren:

- Er ist kein vollständiges Spiel. Renderer, 3D-Engine, KI, Animation, Netzwerk und weitere Teile lädt er aus den DLLs von Crytek
  (`Cry3DEngine.dll`, `CryRenderD3D9.dll`, `CryAISystem.dll` …), die es nur als Programme für x86 und Windows gibt.
- Das Repository nennt für seinen aus dem Crysis-SDK abgeleiteten Code keine freie Lizenz. Hier ist deshalb keine Zeile davon enthalten.
- Crysis setzt 1 GB Arbeitsspeicher und Shader voraus, die Dreamcast hat 16 MB und keine Shader.

Es fehlen also Figuren, Waffen, Fahrzeuge, Gebäude, Handlung, Musik und Mehrspielermodus von Crysis, und das bleibt so.

## Disc bauen

Mit KallistiOS (`scripts/setup-toolchain.sh`), Python 3, NumPy, Pillow und der Schrift DejaVu Sans:

```sh
make -C atoll                                   # build/atoll/atoll.cdi und gdi/, nur die eigene Insel
make -C atoll GAME="/pfad/zu/Crysis SP Demo"    # dazu das Gelände deiner Level
make -C atoll GAME="…" ONLY=island              # nur ein Level
make -C atoll test                              # Importer und Spielregeln auf dem PC
```

`GAME` ist der Ordner des **installierten** Spiels oder eine `level.pak`. Auf eine Disc passen neun Inseln.
**Discs mit fremdem Gelände sind nur für dich**, gib sie nicht weiter. Im Image Creator gibt es das Spiel noch nicht.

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

## Steuerung

| | |
|---|---|
| Stick | umsehen |
| Y, A, X, B | vor, zurück, links, rechts |
| R, L | schießen, rennen |
| Steuerkreuz hoch, runter | springen, ducken |
| Steuerkreuz links, rechts | laden, Impuls |
| Start | Pause |

- Bleib an einem Mast stehen, bis er zurückgesetzt ist. Das weckt seine Maschinen; danach fallen sie aus, und du bekommst einen Impuls dazu.
- Der **Impuls** legt alle Maschinen im Umkreis von 24 m für fünf Sekunden lahm, Treffer zählen dann doppelt.
- Leuchtet die Lampe einer Maschine auf, schießt sie gleich. Geduckt sehen sie dich erst aus der Nähe.

## Stand

- Läuft im Emulator Flycast, meist mit 60 Bildern je Sekunde, auch mit dem Gelände der Demo. Flycast misst die Zeit nicht genau wie die Konsole.
- **Auf einer echten Dreamcast noch nicht getestet**, der Klang wurde nicht angehört.
- Ein Testläufer gewinnt das Spiel auf allen drei Inseln (`tests/sim.c`).
- Es fehlen Spielstände, Vibration und ein Mehrspielermodus.

## Aufbau

| | |
|---|---|
| `src/game.c` | Regeln, Bewegung, Maschinen; läuft auch auf dem PC |
| `src/render.c` | Gelände, Meer, Pflanzen, Maschinen, Schrift |
| `src/main.c` | Menü, Anzeigen, Klang, Controller |
| `tools/atoll` | Importer (`cry`), Inseln (`world`), Bilder (`art`), Klänge (`sounds`) |

GPL v3. Schrift: DejaVu Sans.
