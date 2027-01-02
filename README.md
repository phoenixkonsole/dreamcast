# Doom 3 für Sega Dreamcast (inoffizieller Port)

Ein Port der unter GPL freigegebenen id-Tech-4-Engine (Basis:
[dhewm3](https://github.com/dhewm/dhewm3)) auf den Sega Dreamcast. Das Ziel
ist die bestmögliche Version auf der Hardware, mit den nötigen Kompromissen,
und sie läuft mit den **Originaldaten**: Vollversion oder Demo.

> **Keine Spieldaten enthalten.** Du brauchst deine eigene Kopie von Doom 3
> (Ordner `base/`) oder die frei erhältliche Demo (Ordner `demo/`). Der
> Konverter wandelt sie auf deinem PC in das Dreamcast-Format um. Laut
> Demo-Lizenz dürfen aus der Demo erzeugte Daten nicht weitergegeben
> werden. Fertige Disc-Images mit Spieldaten verteilt dieses Projekt daher nie.

**Status:** Spielbar im Emulator Flycast, getestet mit den drei Karten der Demo.
Auf echter Hardware noch nicht getestet. Offene Punkte: [docs/TODO.md](docs/TODO.md),
Stand: [docs/ROADMAP.md](docs/ROADMAP.md). Ein Disc-Image aus deinen Daten baut
der [Image Creator](tools/gdicreator/README.md).

## Was es sonst noch gibt

Für alles davon baut der [Creator](tools/gdicreator/README.md) die Disc. Demos lädt er selbst.

| Projekt | Kurz |
|---|---|
| [The Dark Mod](docs/THE_DARK_MOD.md) | freies Schleichspiel, eine Mission je Image |
| [Medal of Honor: Allied Assault](mohaa/README.md) | die Mission der freien Demo |
| [Medal of Honor: Spearhead](mohaa/README.md#spearhead-mehrere-spieler-an-einer-konsole) | zwei Karten der freien Demo mit geteiltem Bildschirm für zwei Spieler |
| [Return to Castle Wolfenstein](rtcw/README.md) | die ersten Level aus der freien Demo |
| [Quake II](quake2/README.md) | die drei Level der freien Demo |
| [Kingpin: Life of Crime](quake2/README.md) | die Level der PC-Demo in einem eigenen Programm, nur für Erwachsene |
| [Aliens versus Predator](avp/README.md) | die Demos als Marine, als Alien und als Predator auf einer Disc; nur nicht kommerziell, nur für Erwachsene |
| [Crazy Taxi 3](crazytaxi3/README.md) | der Ablauf der PC-Demo mit ihren eigenen Daten, in einem eigenen Programm |
| [Sonic Heroes](sonicheroes/README.md) | das Level der PC-Demo mit seinen eigenen Daten, in einem eigenen Programm; die Vollversion ist ungetestet |
| [Wolfenstein: Enemy Territory](et/README.md) | das kostenlose Spiel mit geteiltem Bildschirm für bis zu vier Spieler |
| [Jedi Outcast und Jedi Academy](jediknight/README.md) | die Level der freien Demos, mit geteiltem Bildschirm für zwei Spieler |
| [Serious Sam: The First Encounter](sam/README.md) | mit der Demo oder der eigenen Kopie |
| [Descent 3](docs/DESCENT3.md) | der Level der freien Demo, dazu ein Netzwerkspiel |
| [Command & Conquer: Renegade](renegade/README.md) | eine Karte der freien Demo mit Bots |
| [Cro-Mag Rally](cromag/README.md) | das ganze freie Spiel, bis zu vier Spieler im geteilten Bild |
| [Dullsville Drift](dullsville/README.md) | eigenes Rennspiel, ohne fremde Spieldaten |
| [Redline Atlas](redline/README.md) | eigenes Rennspiel, mit Verkehr, Polizei und Karriere; nimmt Strecken, Autos, Klänge und Musik aus zwei kostenlosen Demos oder aus Need for Speed II bis Brennender Asphalt von dir dazu |
| [Sodium Nights](sodium/README.md) | eigenes Straßenrennspiel bei Nacht, mit Drift, Drag, Garage und zwei Spielern; nimmt Stadt, Autos und Klänge aus deiner PC-Demo von Need for Speed Underground dazu |
| [Speed Dreams](speeddreams/README.md) | freier Rennsimulator mit Originalphysik, 14 Strecken, bis zu vier Spieler an einem Bildschirm |
| [Racer](racer/README.md) | Fahrsimulator von Ruud van Gaal mit Originalphysik, geteilter Bildschirm für zwei, Netzwerk bis vier; nur nicht kommerziell |
| [Stunt Rally](stuntrally/README.md) | freies Rallyespiel mit Loopings und Röhren: 18 Strecken, 13 Fahrzeuge, Originalphysik |
| [TORCS](torcs/README.md) | die freie Rennsimulation mit 36 Strecken und geteiltem Bildschirm für bis zu vier Spieler |
| [SPALTZEIT](spaltzeit/README.md) | eigener Shooter mit Zeitreise ([Vorlagen](spaltzeit/CREDITS.md)) |
| [Sega Saturn](saturn/README.md) | Emulator ohne BIOS für dein eigenes Disc-Image, mit Recompiler und Spielständen; schwere Szenen laufen langsamer |
| [Neo Geo](neogeo/README.md) | Emulator ohne BIOS für Discs des Neo Geo CD und für Module (AES/MVS), mit Recompiler; mehrere Spiele auf einer Disc, Disc-Wechsel |
| [PC Engine CD](pcecd/README.md) | Emulator für CDs und HuCards der PC Engine, ohne BIOS und System Card, mit Recompiler, CD-Wechsel und Spielständen; beliebig viele Spiele auf einer Disc |
| [Mega Drive, Mega CD und 32X](megadrive/README.md) | Emulator für Module und Discs ohne BIOS, mit Recompilern für alle vier Prozessoren und Disc-Wechsel und Spielständen im Menü; das 32X läuft mit gedrosselten Prozessoren |
| [Amiga CD32](cd32/README.md) | Emulator ohne Kickstart und Firmware, mit Recompiler und CD-Wechsel; für eigene CDs und die Spiele und Demos aus dem Aminet |
| [PlayStation](playstation/README.md) | Emulator ohne BIOS von Sony für deine eigenen Discs und Homebrew, mehrere auf einer Disc, mit Disc-Wechsel; schwere Szenen lassen Bilder aus oder laufen langsamer |
| [Nintendon't](nintendont/README.md) | Emulator für Homebrew des N64, ohne BIOS, mit Recompiler; beliebig viele ROMs auf einer Disc |
| [Atari Jaguar](jaguar/README.md) | Emulator für Module, Programme und CDs mit Wechsel, ohne BIOS, mit Recompiler; bis zu 300 auf einer Disc |
| [3DO](threedo/README.md) | Emulator ohne BIOS und Firmware für Homebrew, Demos und eigene Discs, mit Recompilern und Disc-Wechsel; nur nicht kommerziell, schwere Spiele laufen langsamer |
| [Browser](docs/BROWSER.md) | NetSurf mit JavaScript, YouTube und Werbeblocker |
| [QRX OS One](qrxos/README.md) | Desktop für Programme von Windows, Amiga und Linux |
| [PureReality](purereality/README.md) | ein Tag in einem Level deines eigenen, unverschlüsselten Spiels mit der Unreal Engine 4; nur im Emulator getestet |

> **Weiteres Projekt in diesem Zweig:** [Dullsville Drift](dullsville/README.md), ein eigenständiges Rennspiel
> im Comic-Stil, startet von CD-R.

## Hauptmenü auf der Dreamcast

Der SH-4 liest die Positionen und Textschlüssel von sechs Schaltflächen und
drei Schwierigkeitsgraden aus der PC-GUI. Getestet wurde die englische Demo
mit `guis/demo_mainmenu.gui`. Die Dreamcast zeichnet die Oberfläche mit
PowerVR2 neu. Abstände und Texte stammen aus der GUI, die Schrift und die
Untermenüs sind für die Konsole angepasst. Die PC-GUI-Skripte, Videos und
Übergänge werden dabei nicht ausgeführt.

| Eingabe | Funktion |
|---|---|
| Steuerkreuz links/rechts | Eintrag im Hauptmenü wechseln |
| Steuerkreuz oben/unten | Reihe oder Einstellung wählen |
| A | Öffnen, bestätigen oder Einstellung ändern |
| B | Zurück zum Hauptmenü |

Unter **Options** lassen sich Akzentfarbe und Marsrotation ändern.
**New Game** setzt den Schwierigkeitsgrad und öffnet die Geometrievorschau,
wenn `area.bin` auf der Disc liegt.
**Load Game** und **Multiplayer** zeigen Hinweise. **Credits** zeigt eine
Kurzfassung und **Exit Game** fragt vor dem Beenden nach. Falls das Layout
oder eine Textur fehlt, öffnet sich ein einfaches technisches Testmenü.

## Einen Kartenbereich ansehen

Erzeuge beide Testräume mit Python und NumPy. Die Halle enthält 624,
die Frachtbucht 484 Dreiecke.

```sh
python3 tools/d3dc/area.py --test-hall area.bin
python3 tools/d3dc/area.py --test-bay area2.bin
```

Alternativ lässt sich ein eigener Bereich für jeden der beiden Plätze exportieren.

```sh
python3 tools/d3dc/area.py --proc eigene.proc --area 0 --origin 0 0 64 area.bin
```

Lege `area.bin` und optional `area2.bin` im Stammverzeichnis des lokalen Disc-Images neben
`1ST_READ.BIN` ab und baue das Image neu. Starte über **New Game**,
wähle den Schwierigkeitsgrad und bestätige mit A. Die Kamera blickt anfangs
in Richtung +X. `--origin` gibt die Augenposition in Kartenkoordinaten an.

### Transportauftrag in den Testräumen

Erzeuge beide Dateien mit dem aktuellen Konverter. Gehe geradeaus zur
orangen Tür. Die Frachtbucht lädt automatisch. Gehe bis zur Mitte der
orange markierten Fläche und drücke A, sobald „COLLECT CARGO“ erscheint.
Gehe mit der Fracht durch den Eingang zurück und erreiche den Startpunkt.
„DELIVERED“ bestätigt den Abschluss. Der Schwierigkeitsgrad beeinflusst
diesen Testauftrag nicht.

| Eingabe | Testräume | Eigene Karten im Viewer |
|---|---|---|
| Steuerkreuz | Laufen | Verschieben |
| Analogstick | Umsehen | Umsehen |
| L / R | – | Absteigen / aufsteigen |
| A | Fracht aufnehmen | Bereich wechseln |
| Start | Auftrag neu starten | Kamera zurücksetzen |
| B | Zurück zum Menü | Zurück zum Menü |

Die Kennungen `DCH1` und `DCB1` aktivieren die festen Kollisionsgrenzen
für Wände, Stützen und Kisten der Testräume. Die Kamera bleibt dabei auf
Augenhöhe. Bei eigenen Karten und älteren Dateien mit `DCA1` bleibt die
freie Kamera aktiv. Beide Plätze müssen denselben Modus verwenden.

Der Viewer projiziert eine prozedurale Metalltextur auf die Flächen
(64 × 64 Pixel, RGB565, 8 KiB VRAM). Eine feste Lichtquelle und ein
kameragebundenes Licht modulieren die Helligkeit an den Eckpunkten.
Helle Markierungen leuchten unabhängig von der Entfernung.
Für eigene Karten gibt es noch keine Kollisionen oder automatischen Übergänge.

Beim Wechsel bleibt die bisherige Geometrie bis zur Prüfung
der neuen Datei erhalten. Beide Testbereiche zusammen benötigen kurzzeitig
44.320 Bytes für Dreiecksdaten. Pro Bereich sind höchstens 2.400 Dreiecke
(96.000 Bytes) zulässig.
Nach dem Beschneiden am Sichtfeld werden pro Bild maximal 3.600 Dreiecke
an PowerVR2 gesendet. Bei Erreichen der Grenze können Flächen fehlen.

## Aufbau

| Ordner | Inhalt |
|---|---|
| `engine/` | id-Tech-4-Engine (dhewm3, GPLv3), wird für den SH-4 angepasst |
| `tools/d3dc/` | PC-Konverter: Originaldaten → Dreamcast-Daten |
| `docs/` | [Architektur](docs/ARCHITEKTUR.md), [Roadmap](docs/ROADMAP.md) und [TODO](docs/TODO.md) |
| `dc/` | Dreamcast-Build (KallistiOS): `source $KOS_BASE/environ.sh && make -C dc` |
| `scripts/` | Toolchain-Einrichtung |

## Start auf der Dreamcast prüfen

Nach dem Build `build/dc/doom3.elf` mit KOS-Debugausgabe starten.
Die Engine sucht unter `/cd/base/` bzw. `/cd/demo/` nach den eigenen
Spieldaten. Der Standardpfad lässt sich mit `+set fs_basepath /sd`
ändern, sofern der Loader Argumente übergibt und die SD-Karte unter
`/sd` eingehängt ist. Der vorgesehene Speicherpfad `/ram` ist flüchtig. Im Demo-Test konnte
die Engine `dhewm.cfg` dort noch nicht schreiben.

Im Debuglog sollten nacheinander die Markierungen `[DC] main`,
`system ready`, `filesystem ready`, `declarations ready` und
`game initialized` erscheinen. KOS gibt dazu jeweils Heap-Statistiken
aus. „in use bytes“ erfasst die aktiven Heap-Belegungen. Statische Daten
und Stack sind darin nicht enthalten. Die letzte erreichte Markierung
grenzt Startfehler ein. Die Ausgabe ist noch keine interaktive Konsole.

### Flycast 2.7 unter Linux

Flycast akzeptiert ELF-Dateien bis 16 MiB. Das Ziel `flycast` erzeugt eine
Kopie ohne Debugsymbole. Die Originaldatei bleibt für die Fehlersuche erhalten.

```sh
make -C dc flycast
FLYCAST=/pfad/zu/flycast scripts/test-flycast.sh
```

Der Test startet ohne Disc und prüft, ob die Engine nach der Systeminitialisierung
die fehlende Datei `default.cfg` meldet. Das Skript beendet Flycast, sobald
das Log Erfolg oder einen Fehler zeigt, und lädt mit `FastGDRomLoad`.
Dauer: ohne Disc 2 s, Demo-Menü ~21 s, Karte ~17 s. `FLYCAST_TIMEOUT`
begrenzt nur hängende Läufe (Standard 30 s, mit Disc 120 s).

Für den Sitzungstest muss ein lokales, bootfähiges Disc-Image den aktuellen
SH-4-Build als `1ST_READ.BIN` und die eigene `demo/demo00.pk4` enthalten.
Ein früher erstelltes Image wird durch `make` nicht aktualisiert.
`scripts/make-test-disc.sh` baut das GDI in wenigen Sekunden neu
(braucht `genisoimage` und `makeip` aus KOS). Das Image enthält die
Demo-Daten und darf laut Demo-Lizenz nicht weitergegeben werden. `out/`
ist deshalb von git ausgeschlossen.

```sh
make -C dc flycast
scripts/make-test-disc.sh /pfad/zu/demo/demo00.pk4      # → out/test-disc/disc.gdi
FLYCAST=/pfad/zu/flycast scripts/test-flycast.sh --demo out/test-disc/disc.gdi
```

Auf Linux-Rechnern oder Containern ohne Bildschirm und ohne D-Bus kann
Flycast von Flathub dienen. `scripts/flycast-flatpak.sh` startet es außerhalb
der Sandbox mit Runtime und Mesa-Erweiterung:

```sh
flatpak install flathub org.flycast.Flycast runtime/org.freedesktop.Platform.GL.default/x86_64/26.08
FLYCAST=scripts/flycast-flatpak.sh scripts/test-flycast.sh --demo out/test-disc/disc.gdi
```

Im Test mit 16 MiB RAM erreicht Flycast 2.7 die Meldung
`[DC] 300 frames returned`. Die Engine kompiliert `script/doom_main.script`
mit 67.783 Anweisungen und 2.108 Funktionen. Die Anweisungen werden in
Blöcken zu 512 Einträgen angelegt. Definitionstexte werden bei Bedarf
aus der Disc nachgeladen. Das kann zusätzliche Lesezugriffe verursachen.

| Messpunkt | Belegter Heap in Bytes |
|---|---:|
| Erste Definitionen geladen | 3.449.404 |
| Vor dem Start der Skript-VM | 5.124.108 |
| Skripte kompiliert | 8.134.844 |
| Spiellogik geladen | 8.794.396 |
| Nach dem ersten Schleifendurchlauf | 8.834.060 |
| Nach 300 Schleifendurchläufen im Menü | 8.834.060 |
| Nach 300 Durchläufen mit geöffneter Testhalle | 8.859.028 |

Der SH-4-Linker meldet 6.572.796 Bytes für Code, Daten und BSS.
Nach dem Laden der vier Menütexturen meldet PowerVR2 4.413.032 freie
VRAM-Bytes. Der Test verlangt `[DC] PC menu ready` und 300 Durchläufe.
Die ältere Meldung `headless session` bezieht sich auf den Engine-Teil ohne
OpenGL. Die separate PowerVR-Ausgabe startet danach. Der Test lädt keine
Karte und prüft keinen Ton.

### Karte laden

Auf der Dreamcast gibt es keine Kommandozeile. Stattdessen führt die Engine
nach dem Start `dc_startup.cfg` aus dem Spielverzeichnis aus. Meldungen über die
serielle Schnittstelle schreibt das Programm nur, wenn `SERIAL.TXT` auf der Disc
liegt (Test-Discs haben die Datei), denn jedes Zeichen kostet Zeit.
`make-test-disc.sh --map` schreibt `dc_startup.cfg`, `--overlay` legt die
Engine-Kartendateien des Konverters über die pk4:

```sh
python3 tools/d3dc/convert.py engine /pfad/zu/demo out/engine
python3 tools/d3dc/convert.py sounds /pfad/zu/demo out/engine    # ohne dcsound.bnk bleibt es still
python3 tools/d3dc/convert.py scripts /pfad/zu/demo out/engine   # braucht make -C dc analysis
python3 tools/d3dc/convert.py textures /pfad/zu/demo out/textures
python3 tools/d3dc/convert.py render  /pfad/zu/demo out/textures out/engine
scripts/make-test-disc.sh --map game/demo_mars_city1 --overlay out/engine /pfad/zu/demo/demo00.pk4 out/test-map
FLYCAST=... scripts/test-flycast.sh --map out/test-map/disc.gdi
```

`convert.py engine` schreibt außerdem die Kollision jeder Karte binär
(`.dcm`); die Engine nimmt sie statt der `.cm`, wenn die Geometrie-CRC passt.
Es teilt jede Karte in Segmente (`--segment-mb`, Standard 2 MB für
Kollision und Entities, 0 = nicht teilen). Den Speicher der Entities schätzt
es aus ihren Definitionen (`def/*.def`): Spawn-Klasse, GUIs und Modelle,
geeicht am Analyse-Build (`DC_MEMLOG=1` gibt die Kosten jeder Entity aus). Unter dem Kartennamen liegt das Segment mit dem
Spielerstart, alle Segmente zusätzlich als `<karte>_seg<n>`, die sich zum
Testen einzeln laden lassen (`+map game/demo_mars_city1_seg3`). Beim Laufen
über eine Grenze lädt die Engine das nächste Segment; dafür stehen in
`<karte>.dcs` die Segmente der Areas und die Namen aller Entities. Overlays
ohne `.dcs` (Format `DCS3`) müssen neu erzeugt werden.
`DC_SEGTEST=20` lässt den Analyse-Build alle Segmente zweimal besuchen und
vergleicht die Zustände; `make -C dc OPT="-Os -DDC_SEGTOUR"` baut dieselbe
Rundreise für die Dreamcast.
Daneben schreibt es KI-Daten (`.aas48.dcb`, pro Segment) und alle
Animationen (`.md5anim.dca`, 16 Bit, Bilddaten werden erst beim Abspielen
geladen) und alle Figuren-Meshes (`.md5mesh.dmb`, stückweise gelesen, die
Geometrie erst beim ersten Zeichnen, die Gewichte schon skaliert) binär.
Ein Overlay mit älteren `.dmb` (Version 1) muss neu erzeugt werden. `DC_MD5CHECK=1` vergleicht im Analyse-Build
jedes `.dmb` mit dem Text und gibt den Fehler der gepackten Gewichte aus.

Der Analyse-Build prüft die Kollision gegen die Originalstrukturen:
`DC_TRACETEST=<n>` führt nach jedem Kartenstart n zufällige Abfragen aus und
gibt eine Prüfsumme aus. Zum Vergleich einen zweiten Build mit
`make -C dc analysis ANA_BUILD=../build/analysis-orig ANA_EXTRA=-DDC_CM_ORIGINAL`
bauen; bitgleiche Summen gibt es nur mit SSE-Arithmetik
(`ANA_EXTRA="-msse2 -mfpmath=sse -U__SSE__ -U__SSE2__ -U__MMX__"` für beide).

`convert.py scripts` kompiliert die Spielskripte mit dem Analyse-Build
auf dem PC und schreibt `script/doom_main.script.dcbin`. Die Engine lädt das
fertige Programm in 0,8 s, statt 21 s zu kompilieren. Der Lauf schreibt auch
alle statischen Modelle (`.lwo.dsm`, `.ase.dsm`) und ihre Kollision
(`.lwo.dcm`, `.ase.dcm`) fertig ins Overlay, sonst müsste die Dreamcast sie
beim Segmentwechsel aus den Originalen berechnen. Haben sich Spielcode oder
Skripte geändert, kompiliert sie wie bisher. Auch der Demo-Test profitiert
davon: `make-test-disc.sh --overlay out/engine …`.

`convert.py render` schreibt, was der Renderer (`dc/sys/dc_world.cpp`) zeichnet:
pro Karte `<karte>.dcw` mit der Geometrie aller Areas und dem gebackenen
Licht, dazu `dcworld/` mit Figuren, Materialtabelle und allen Texturen in
einer Datei. Ohne diese Dateien bleibt nach dem Laden das Menü stehen.
`convert.py textures` wandelt auch Schriften und GUI-Bilder um und behält beim
nächsten Lauf, was schon fertig ist. Hände, Waffen, Köpfe und Gegner werden größer
und bekommen wie alle Figuren das Relief ihrer Normal-Maps (`d3dc/viewmodels.py`). Was noch fehlt, steht in
[TODO](docs/TODO.md).

Der Test gibt die Heap-Marken `[DC] map: …` aus. Test-Discs enthalten einen
Dateiindex (`scripts/disc_index.py`), mit dem die Engine Dateien ohne
Verzeichnissuche öffnet; ohne ihn läuft alles über KOS, nur langsamer.

`make -C dc PROFILE=1 BUILD=../build/prof ../build/prof/doom3.elf` baut mit
Stichproben des Programmzählers; `dc/tools/profile.py ELF LOG VON BIS`
summiert sie nach Funktionen.

### Steuerung

| Taste | Funktion |
|---|---|
| Stick | Umsehen |
| Y / A / X / B | vor / zurück / links / rechts; Y zweimal: rennen |
| R | Schießen, Bildschirme bedienen (dort auch A) |
| L | Springen |
| Steuerkreuz | hoch: Taschenlampe, runter: ducken, links: nachladen, rechts: nächste Waffe |
| L + Steuerkreuz | hoch: PDA, runter: Zoom, links: vorige Waffe, rechts: Fäuste |
| Start | Pausenmenü, Zwischensequenz überspringen |

**Speichern** geht im Pausenmenü auf eine Speicherkarte (VMU), laden dort oder
über „Load Game“ im Titelmenü. Ein Spielstand braucht je nach Karte 100 bis
190 der 200 Blöcke, also passt einer auf jede VMU; ein neuer ersetzt den alten.
Speichern dauert knapp 20 Sekunden. Die Einstellungen landen ebenfalls dort.

Die Belegung sind gewöhnliche Engine-Bindungen (`bind JOY_DPAD_UP "_impulse11"`)
und lässt sich in `dc_startup.cfg` ändern. In Flycast liegen die Tasten auf der
Tastatur: X/C/S/D = A/B/X/Y, Enter = Start, Pfeile, I/J/K/L = Stick, F/V = L/R.

Ein **Rumble-Pack** (Jump Pack) im Controller bebt bei Schüssen und Treffern,
abschaltbar im Pausenmenü (`in_rumble`).

**Tastatur und Maus** des Dreamcast funktionieren zusätzlich zum Controller,
mit der Belegung der PC-Version: WASD, Maus, linke Taste schießt, rechte
springt, Mausrad wechselt die Waffe, F Taschenlampe, R nachladen, C ducken,
Tab PDA, Esc Pausenmenü. Unter „Options“ und im Pausenmenü lassen sie sich
abschalten (`in_keyboardMouse`), dort steht auch die Mausgeschwindigkeit. In
Flycast: Anschluss A Maus (`input:device1=6`), Anschluss B Tastatur
(`input:device2=5`, `input:maple_sdl_keyboard=1`), Strg+Alt fängt die Maus.

### Analyse-Build für Speicherprofile

`make -C dc analysis` baut dieselbe Engine mit denselben Einstellungen als
32-Bit-Linux-Programm (braucht `g++-multilib`). Es dient nicht als Test,
sondern für `valgrind --tool=massif`, das unter KOS fehlt:

```sh
valgrind --tool=massif build/analysis/doom3-analysis +set fs_basepath /pfad +set fs_game demo +map game/demo_mars_city1 +quit
```

Den Blockspeicher kann man unabhängig von KOS auf dem Host testen.

```sh
c++ -std=c++11 dc/tests/paged_statements.cpp -o /tmp/pages && /tmp/pages
```

## Disc-Image erstellen

Am einfachsten mit dem [Image Creator](tools/gdicreator/README.md) (Windows,
macOS, Linux): Er macht aus den eigenen Spieldaten in einem Schritt ein GDI
oder ein brennbares CDI. Die folgenden Abschnitte beschreiben die Einzelschritte.

## Konverter benutzen

Voraussetzungen: Python 3.10+, `numpy`, `Pillow` und `pvrtex` aus KallistiOS
(wird von `scripts/setup-toolchain.sh` mitgebaut).

```sh
export KOS_BASE=/pfad/zu/kallistios
python3 tools/d3dc/convert.py scan      "/Spiele/Doom 3/base"
python3 tools/d3dc/convert.py materials "/Spiele/Doom 3/base"
python3 tools/d3dc/convert.py textures  "/Spiele/Doom 3/base" out/
python3 tools/d3dc/convert.py maps      "/Spiele/Doom 3/base" --textures out/
python3 tools/d3dc/convert.py world     "/Spiele/Doom 3/base"
python3 tools/d3dc/convert.py segments  "/Spiele/Doom 3/base"
```

Tests (laufen ohne Spieldaten):

```sh
cd tools/d3dc && python3 -m unittest discover -s tests -v
```

## Lizenz

GPLv3, siehe [engine/COPYING.txt](engine/COPYING.txt). Doom 3 ist eine Marke
von id Software. Dieses Projekt steht in keiner Verbindung zu id Software
oder ZeniMax/Bethesda.

## Performance

[Flycast-Messwerte und Anleitung für den A/B-Test](docs/PERFORMANCE.md)
