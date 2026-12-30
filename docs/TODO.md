# TODO

Offene Arbeiten am Port, nach Priorität. Stand: Dezember 2026.
Erledigtes und Messwerte stehen in [ROADMAP.md](ROADMAP.md),
[ARCHITEKTUR.md](ARCHITEKTUR.md) und [PERFORMANCE.md](PERFORMANCE.md).

🔴 hoch · 🟠 mittel · 🟢 niedrig

## Optimierungen

| Optimierung | Potenzial | Priorität | Stand |
|---|---|---|---|
| Offline berechnete Beleuchtung | Hoch | 🔴 | Prototyp: Vertex-Licht in den Testräumen (DCA3). Echte Karten: Vertex-Licht mit Schatten (`convert.py render`). Flackernde und schaltbare Lampen als eigene Ebenen. Fehlt: Normal-Maps einbeziehen |
| Sichtbarkeitsberechnung mittels PVS | Hoch | 🔴 | Prototyp: Raumsichtbarkeit (DCP3) im Viewer. Echte Karten: Portale zur Laufzeit. Fehlt: vorberechnetes PVS, Nutzung auch für KI und Entity-Updates |
| LOD für Modelle und Geometrie | Hoch | 🟠 | Figuren haben zwei gröbere Fassungen (`skinlod.py`), eingerechnete Dekoration eine. Fehlt: einzelne statische Modelle (LWO) |
| Komprimierte Skelettanimationen | Hoch | ✅ | 16 Bit je Komponente (`.md5anim.dca`), Bilddaten in einem Zwischenspeicher mit fester Größe |
| ADPCM-Audio über AICA | Hoch | ✅ | Konverter (`convert.py sounds`), Backend mit 28 Stimmen und 6 Streams, Menümusik. Hall über den DSP. Fehlt: Test auf echter Hardware |
| Speicherpools gegen Fragmentierung | Mittel | 🟠 | Teilweise: blockweise Skriptanweisungen, malloc statt idHeap. Beim Laden gemessen: unter 1 % des Heaps in Löchern. Offen für Segmentwechsel: Pool pro Segment, der beim Segmentwechsel komplett freigegeben wird |
| DMA-Streaming vom GD-ROM | Mittel | 🟠 | Teilweise: KOS-Lesethread mit Vorhersage für VQ-Panels. Fehlt: DMA-Lesen direkt in Zielpuffer, Segmentdaten im Hintergrund |
| Dynamische Renderauflösung | Mittel | 🟠 | Nicht begonnen. PVR-Ausgabe kleiner rendern und skalieren, wenn die Bildzeit über 33 ms steigt |
| SH-4-Assembler für kritische Routinen | Mittel | 🟠 | Teilweise: KOS-Intrinsics (`mat_trans`, `fipr`) in Kamera und Skinning. Fehlt: Store-Queue-Übergabe an den TA, Skinning- und Clipping-Schleifen in Assembler |

## Tricks der Xbox-Fassung

Belegt sind: Karten geteilt, Karten gekürzt, Texturen kleiner, Bild heller.
Details in [ARCHITEKTUR.md](ARCHITEKTUR.md#4a-tricks-der-xbox-fassung).

- [x] Karten teilen: siehe Segmente unter „Speicher“
- 🟠 Karten kürzen: Konverter-Liste pro Karte mit Areas, die entfallen
  (Nebenräume ohne Spielinhalt), inklusive ihrer Entities
- 🟠 Bild heller: Helligkeitsfaktor und Mindestumgebungslicht beim
  Lightmap-Backen, Gammakurve für Röhrenfernseher
- 🟢 Texturen kleiner: bereits über VQ und Fernstufen, Obergrenze pro
  Karte im Konverter einstellbar machen

## Speicher

Alle drei Demo-Karten laufen in Teilen, siehe „Übergänge zwischen Segmenten“.
Die Messwerte der erledigten Punkte sind der Stand, als sie entstanden.

- [x] Grundbedarf nach dem Start 8,7 → 6,3 MB (Flycast)
  - [x] Skript-VM 2,9 → 2,3 MB: Anweisungen mit 16-Bit-Slots statt Zeigern
    (20 → 12 Byte), Variablendefinitionen aus einem Blockpool, ihre Namen
    in einem Namenspool
  - [x] pk4-Index: Namen im Pool, 12 statt 44 Byte je Eintrag (−0,67 MB)
  - [x] Decl-Namen im Pool (−0,33 MB), Sprachtabelle im Pool (−0,24 MB)
  - [x] `idSmokeParticles`: 512 statt 10.000 Partikel (−0,61 MB)
- 🟠 Grundbedarf weiter senken (Ziel ≤ 6 MB)
  - Klassentypen `idTypeInfo` (0,38 MB), Skripttypen (0,2 MB)
  - Blockcache der Disc (128 KB) bleibt, Karten laden auch danach
- [x] Binäres Kollisionsformat `.dcm` (Konverter `convert.py engine`) und
  Engine-Loader mit 16-KB-Puffer: Die 7,4 MB Text am Stück entfallen,
  Laden 217 → 130 ms (Host), Ergebnis identisch zum Text
- [x] `idDict`-Hashes kleiner (32 statt 128 Buckets, Kartenentities 16 statt 64):
  `.map` 1,5 → 1,1 MB
- [x] Kompakte Kollisionsstrukturen, Stufe 1 (`mars_city1` 5,55 → 4,34 MB,
  `mc_underground` 12,5 → 9,6 MB): Vertices 24 → 12 B, Kanten 36 → 20 B.
  Die Zwischenstände der Trace-Berechnung (`checkcount`, `side`, `sideSet`)
  liegen in einer Tabelle nur für die Elemente des laufenden Traces (`CM_S`),
  Kanten nutzen 16-Bit-Vertexnummern. Geprüft mit `DC_TRACETEST`: 300.000
  Abfragen auf allen Demo-Karten bitgleich zu den Originalstrukturen
  (SSE-Host-Build mit `DC_CM_ORIGINAL`), ~4 % langsamer
- 🔴 Kompakte Kollisionsstrukturen, Stufe 2: Polygone (1,56 MB für
  `mars_city1`, 60 B + Kantenliste) mit gemeinsamer Ebenentabelle und
  16-Bit-Bounds, Brushes (0,56 MB) ebenso, Knotenverweise (0,45 MB) als Felder
- [x] Skript-Globals 290 → 192 KB (Originalwert; die Demo braucht 147 KB)
- [x] Karten in Segmente geteilt (`convert.py engine --segment-mb 1`):
  Pro Segment eine `.map` mit seinen Entities und eine `.dcm` mit der
  Weltkollision seiner Areas und den Kollisionsmodellen seiner Entities,
  Knotenbaum beschnitten. Das Segment mit dem Spielerstart liegt auch unter
  dem Kartennamen, die übrigen als `<karte>_seg<n>` mit Teststartpunkt.
  `mars_city1` 7, `mars_city2` 12, `mc_underground` 16 Segmente mit
  0,4–1,6 MB Kollision. Alle 35 laufen auf dem Host.
- [x] Kartenskripte laufen in Segmenten weiter: Ein Ereignis mit einer
  Entity aus einem nicht geladenen Segment wird übersprungen (sicherer
  Rückgabewert wie bei Aufrufen auf fehlende Objekte), der Thread wartet
  einen Frame, damit Warteschleifen nicht durchdrehen. Vorher brachen die
  Hauptthreads von `map_marscity1` und `map_mc_underground` ab. Alle 35
  Segmente laufen ohne abgebrochenen Thread.
- [x] Übergänge zwischen Segmenten (`game/Segments_dc.cpp`): Verlässt der
  Spieler das Segment um mehr als eine Türtiefe, zeigt das Bild „LOADING“ und
  das Nachbarsegment kommt. Spieler, Waffen, der Aufzug unter dem Spieler und
  alles, was hinübergelaufen oder -gerollt ist, bleibt. Tote, Entferntes und
  der Zustand von Türen, Licht und Auslösern steht in wenigen Bytes je Entity
  und auch im Spielstand. Skriptaufrufe an Entities eines nicht geladenen
  Segments warten, bis es kommt.
  - Kameras und Teleports holen den Spieler: Löst etwas eine Kamera oder einen
    Teleport in einem anderen Segment aus, wird es sofort geladen (schwarzes
    Bild mit „LOADING“). Vorher blieb das Intro von `mars_city1` nach der
    Fensterszene stehen. Darsteller, die mit einer Kamera starten, liegen auch
    in deren Segment. `.dcs` (DCS3) nennt Kameras und Teleports
  - Rundreise im Analyse-Build (`DC_SEGTEST=20`): alle 97 Segmente der drei
    Karten zweimal, in der Mitte gespeichert und geladen, kein Zustand weicht
    ab, der Adress-Prüfer meldet nichts.
  - Dieselbe Rundreise auf der Dreamcast (Build mit `-DDC_SEGTOUR`, Flycast):
    alle drei Karten zweimal, 194 Wechsel, kein Abbruch, kein Zustand weicht
    ab, 1,8–6,5 s je Wechsel.
  - [x] Suche nach Unbenutztem in einem Lauf statt vier, keine serielle
    Ausgabe ohne `SERIAL.TXT`: 1,5–1,8 s statt 2,4–2,7 s (Flycast),
    siehe `PERFORMANCE.md`. Offen: `.gui`-Dateien lose auf die Disc
  - Speicher: Skriptanweisungen liegen seitenweise im Tonspeicher (~540 KB),
    Dateinamen der PC-Bilder und -Töne werden nicht mehr gemerkt,
    statische Modelle (`.dsm`) und ihre Kollision (`.lwo.dcm`) kommen fertig von
    der Disc, `.dcs` nennt vorab die Entities jedes Segments. Kanten der
    Kollision 12 statt 20 Byte, Kollisionskörper gepackt (2,9 KB → ~0,7 KB),
    Stack der Engine 128 statt 256 KB (74 KB benutzt, Zeile `stack:` im
    Speicherbericht).
- [x] Speicher über viele Wechsel: Dauergeräusche enden mit ihrem Objekt (nach
  37 Wechseln liefen über 200 verwaiste Klangquellen weiter), freie Klangquellen
  und Entity-Definitionen werden beim Wechsel freigegeben. Offen: Materialien,
  auf die Partikel, Skins und GUIs zeigen, wachsen weiter (~0,3 MB je Rundreise)
- 🟠 `mc_underground` Segment 1 und 22 (je eine Portal-Area) lassen nach dem
  Laden nur wenig Heap frei. Weitere Kandidaten: Namen und Objekte der
  Deklarationen (~1,3 MB), Variablen der Skripte (~0,55 MB).
- 🟠 Wechsel auf echter Hardware messen: Texte der Deklarationen werden einzeln
  nachgelesen, seit `dctext/` ohne Entpacken und mit 4 KB je Text. Bleiben die
  Kopfbewegungen zu teuer: die Texte je Karte gesammelt ablegen.
- [x] KI-Daten binär (`<datei>.aas48.dcb`, gestreamt über 16 KB) und pro
  Segment nur mit den Erreichbarkeiten innerhalb des Segments
  (`mars_city1`: 3.509 statt 10.985). Text- und Binärlader ergeben auf
  allen drei Karten dieselbe Prüfsumme. In Flycast lädt `demo_mars_city1`
  jetzt auch die KI-Daten (+1,1 MB, 9,34 MB belegt) und scheitert am
  ersten Charaktermodell. Die KI-Areas selbst (Flächen, Knoten) liegen
  noch vollständig in jedem Segment.
- [x] Animationen binär (`<datei>.md5anim.dca`, 97,6 MB Text → 15,3 MB):
  Komponenten auf 16 Bit mit Wertebereich pro Komponente, Bounds auf ganze
  Einheiten nach außen gerundet. Im Speicher bleiben nur Kopf und
  Gelenktabelle (8 Byte pro Gelenk); die Bilddaten werden beim Abspielen
  in einen LRU-Cache geladen (`dc_animCacheKB`, Standard 1024).
  `DC_ANIMCHECK` vergleicht im Host-Build jede Animation mit dem Text:
  größte Abweichung 0,006 (Quaternion) und 0,075 Einheiten (Raumschiff mit
  ~10.000 Einheiten Weg). Host-Spitze des Startsegments 33,3 → 22,3 MB.
- [x] KI-Gebiete außerhalb des Kartenteils teilen sich einen Eintrag (vorher
  60 Byte für jedes der bis zu 10.000 Gebiete einer Karte, am Stück). Routen
  von 4.000 Gebietspaaren je Teil sind gleich geblieben. Der Zwischenspeicher
  für Routen darf 256 KB statt 2 MB groß werden.
- 🔴 Animationen beim Abspielen vom GD-ROM: lange Sequenzen (bis 0,7 MB)
  laden synchron. Vorab laden, wenn ein Skript eine Sequenz ankündigt.
- [x] `.bss` 2,74 → 1,43 MB: Netzwerk-Server/-Client auf einen Client
  (`MAX_ASYNC_CLIENTS` 1, 16 Challenges), Befehls-Demo-Log aus,
  Schiebetabellen 512 statt 4096 Einträge (mit Fehlerprüfung),
  Multiplayer-Spawnpunkte 256, Konsolenhistorie 8, Befehlspuffer 16 KB,
  `va`/`FloatArrayToString` kleiner (`va` jetzt mit Längenprüfung).
  Skript-VM: globale Variablen und Funktionsliste in der Größe des
  vorkompilierten Programms (+4 KB/+64 Reserve), Startwerte der Variablen
  dünn besetzt (147 → 26 KB). Vorkompilierte Skripte bleiben byte-gleich.
- [x] `idImage` ohne eingebetteten Hintergrund-Ladepuffer (1.232 → 132
  Byte pro Bild, der Puffer entsteht nur beim Hintergrundladen).
- [x] Hänger beim Lesen kleiner Dateien behoben: KOS holt den Rest unter
  32 Byte am Ende eines CD-Streams mit einer Anfrage, die in Flycast nie
  fertig wird (2.036-Byte-Datei). `dc_discio` beendet den Stream vor dem
  Rest.
- [x] Kollisionsbäume aus Render-Modellen: Knoten mit höchstens 8
  eigenen Polygonen/Brushes werden nicht weiter geteilt. Das Außengelände
  von `mars_city1` hatte 25.862 Knoten für 2.313 Polygone (1,19 → 0,44 MB,
  alle 28 Modelle 1,45 → 0,70 MB).
- [x] Silhouetten-Indizes der Modelle werden nach dem Laden freigegeben
  (nur für Stencil-Schatten), leere Blöcke der Dreieckspools gehen an den
  Heap zurück (Spitze auf dem Host −0,75 MB).
- [x] Mehrspieler-GUIs (Menü, Scoreboard, Chat, Zuschauer) werden im
  Einzelspieler nicht geladen (0,7 MB).
- [x] Skript-Threads mit wachsendem Stack (1,5 KB Start statt fest 12 KB;
  alle 38 Demo-Karten brauchen höchstens 1,3 KB). Jeder NPC hat drei
  Animations-Threads.
- [x] Segmente nach Entity-Kosten (Kostenmodell aus den Entity-Defs,
  pro Segment im Median 12 % genau): `mars_city1` 23 Segmente, das
  Startsegment hat 216 statt 437 Entities. Es ist eine einzige Portal-Area
  (~3,1 MB Entities geschätzt) und lässt sich so nicht weiter teilen;
  Flycast lädt bis ~48 Entities (10,35 MB). Segmente ohne Entity mit Ort
  bekommen einen Startpunkt neben einem Portal. Alle 100 Karten und
  Segmente laufen auf dem Host.
- [x] Geprüft und verworfen: Figuren fern vom Spielerstart später
  spawnen. In den Startsegmenten aller drei Demo-Karten steht keine Figur
  weiter als 1024 Einheiten entfernt (Intro-Szenen), der Gewinn war 32 KB.
- [x] Skript-Anweisungen ohne Zeilen-/Dateinummer (8 statt 12 Byte,
  Grundlast 6,43 → 6,16 MB). Die Winding-Listen der Kollision (490 KB)
  entstehen erst beim Zerschneiden von Brushes, nicht mehr für jedes
  Render-Modell. Flycast spawnt jetzt über 50 Entities.
- [x] MD5-Meshes binär (`.md5mesh.dmb`, 9,4 MB Text → 3,1 MB), auf dem PC
  bitgleich zum Text. Die Gewichte liegen gepackt im Speicher (10 statt
  24 Byte, Fehler in der Grundpose höchstens 0,02 Einheiten beim großen
  Raumschiff): die Meshes von demo_mars_city1 1,53 → 0,88 MB.
- [x] LWO-Modelle behielten für jede Oberfläche Indizes für alle Polygone
  der Ebene (Außenkulisse mc_outside.lwo 720 → 307 KB).
- [x] PDA-GUI (775 KB) nur geladen, solange das PDA offen ist; der
  Missionstext eines Ziel-Triggers wird beim Öffnen gesetzt.
- [x] Fallengelassene Gegenstände, Gibs und Ragdolls (`def_drop*`) werden
  nicht mehr mit jeder Figur vorgeladen, sondern beim Fallenlassen.
- [x] Grundlast: Event-Tabellen der Klassen mit 16-Bit-Indizes (−238 KB),
  pk4-Verzeichnisse einmal statt in jedem Dateinamen (−261 KB). In
  Flycast 6,16 → 5,72 MB nach dem Engine-Start, 7,88 MB nach dem Laden
  der Karte; demo_mars_city1 spawnt über 100 von 216 Entities.
- [x] GUIs: Glyphen der Schriften 36 statt 80 Byte (241 → 109 KB für die
  vier Schriften des HUD), Listen nach dem Einlesen auf ihre Größe
  gekürzt (jede `idList` reserviert 16 Plätze). GUIs der Karte
  1,72 → 1,54 MB, HUD 659 → 577 KB. Gemessen (Analyse-Build,
  `DC_GUITEST=<gui>` lädt nur ein GUI): alle 145 Fenster des HUD zusammen
  269 KB, die Ereignis-Skripte des Desktops 130 KB, Schriften 109 KB.
  Multiplayer- und Debug-Fenster kosten unter 10 KB; das HUD inhaltlich
  zu kürzen bringt wenig. Der LWO-Loader legt seine Hilfstabellen pro
  Oberfläche an (vorher 241 KB pro Oberfläche bei mc_outside.lwo).
- [x] Volle Szenen, vor allem das Intro mit dem Fenster zum Mars: 78–84 → 39–44 ms
  pro Bild (Monitore aus einer Aufzeichnung, grobe Fassung ferner Figuren,
  Materialien beim Laden), siehe `docs/PERFORMANCE.md`
- [x] Spiellogik in vollen Räumen: The Dark Mod mit Gästen 57 → 40 ms, Intro
  mit Fenster 39–44 → 36–40 ms pro Bild, siehe `docs/PERFORMANCE.md`
- [x] GUIs in der Welt (Konsolen, Monitore, Türen, Aufzüge) ohne
  Fensterbaum, solange sie nicht benutzt werden: nach dem Laden werden die
  Fenster wieder freigegeben, beim Zeichnen, bei Eingaben, benannten
  Ereignissen, Aktivierung oder Trigger neu eingelesen. Nur gezeichnete
  GUIs werden nach 5 s ohne Zeichnen wieder freigegeben, wenn sie zusammen
  über 1 MB belegen oder der Speicher knapp ist; GUIs mit
  Ereignissen bleiben, weil Skripte Zustand in Fenstervariablen halten.
  Der Zustand (`idDict`) bleibt immer. Entities von demo_mars_city1
  4,18 → 3,50 MB (Host), in Flycast bei Entity 100 9,85 statt 10,40 MB.
  Offen: Timeline-Animationen einer neu eingelesenen GUI beginnen von
  vorn. Das Einlesen dauert 9–49 ms pro Monitor (Flycast), darum
  werden die Monitore nahe dem Start beim Laden vorbereitet, siehe
  `docs/PERFORMANCE.md`; weiter entfernte kosten das noch beim ersten Anblick.
- [x] Kollisionsmodelle aus Rendermodellen: Polygone nach dem Aufbau in
  einen Block kopiert (vorher je eine Allokation, Löcher durch das
  Verschmelzen), Blätter des BSP-Baums bis 32 statt 8 Einträge
  (`DC_CMLEAF=<n>` im Analyse-Build zum Vergleichen). mc_outside.lwo
  442 → 329 KB (2716 → 598 Knoten, 8176 → 4673 Polygon-Referenzen),
  alle Rendermodell-Kollisionen der Karte 605 → 478 KB.
  Nachgemessen mit 20000 Traces je Modell (`DC_TRACETEST`, jetzt auch für
  Rendermodelle): gleich schnell; 96 von 800000 Ergebnissen weichen um
  mehr als 1 % der Strecke ab, weil andere Polygone verschmolzen werden.
- [x] Speichermangel wird gemeldet: `Mem_Alloc` gab NULL zurück, und ohne
  MMU lief die Engine damit weiter. Der frühere Stand „über Entity 150“
  war so entstanden (Kantenfeld von mc_outside.lwo = NULL). Jetzt hält sie
  an und druckt Größe, Aufrufer, Karten-Entity und die Belegung des Heaps
  nach Blockgröße (`DC_HeapWalk`). `scripts/test-flycast.sh` bricht nur
  noch bei echten Fehlern ab, nicht bei der Meldung von KOS' `sbrk`.
- [x] Fragmentierung gemessen: beim Laden von demo_mars_city1 liegen nur
  30–90 KB in Löchern. Pools für kleine Blöcke lohnen sich dort nicht.
- [x] Aufbau der Kollisionsmodelle ohne Speicherspitze: keine
  Winding-Listen (492 KB) für Modelle ohne Brushes, Hashtabellen nach dem
  Verschmelzen freigegeben, Felder an Ort und Stelle gekürzt.
- [x] Spieler und erste Frames (Host 13,18 → 10,99 MB nach 10 Frames):
  - MD5-Meshes erst beim ersten Zeichnen, beim Laden nur Gelenke und
    Bounds (`.dmb` Version 2, Overlay neu erzeugen). Sie bleiben danach
    bis zum Kartenwechsel im Speicher.
  - Waffen (Modell, Animationen, Sounds) erst, wenn der Spieler sie besitzt
  - Decl-Objekte 40 statt 64 Byte plus malloc-Kopf, aus Blöcken zu 128
    (Quelltext-Prüfsumme je Decl entfällt, die Disc ist unveränderlich)
  - Sprachtabelle als sortierte Liste mit Zahlenschlüsseln (298 → 202 KB)
  - `idClip`: 1.024 statt 8.192 Sektoren (−140 KB)
  - Seite des ungenutzten `idHeap` entfällt (−64 KB), BSP-Knoten 24 Byte
  - Bei vollem Heap gibt der Animations-Cache Frames frei, bevor die
    Engine anhält
- [x] **`demo_mars_city1` lädt in Flycast** (alle 216 Entities, Spieler)
  und rechnet 10 Spiel-Frames: 11,17 von 11,33 MB belegt, etwa 80 KB frei.
- [x] Lange Animationen (über 48 KB Bilddaten) lesen zwei Fenster von
  12 KB von der Disc statt der ganzen Datei
- [x] Geometrie statischer Modelle liegt nach dem Laden im VRAM (24 statt
  60 Byte pro Vertex, `R_DC_MoveGeometry`), Puffer der Schattenvolumen
  entfallen (272 KB). Nach dem Laden sind etwa 630 KB frei, die sich der
  Animations-Cache beim Spielen teilt. Vorher verdrängten sich die
  Animationen der Zwischensequenz gegenseitig, und die Hauptschleife stand.
- [x] **Die Karte wird gezeichnet** (`dc/sys/dc_world.cpp`), siehe Grafik
- 🟠 Mehr Reserve für Waffen, GUIs und Figuren im Spielverlauf
- [x] Deklarationen liegen ein zweites Mal ungepackt auf der Disc (`dctext/`,
  `lean.texts`): Waffe ziehen 94 → 59 ms, Wechsel des Kartenteils 4,4 → 3,0 s,
  siehe [PERFORMANCE.md](PERFORMANCE.md)
- 🟠 Rest beim ersten Ziehen einer Waffe: Animation und Geschoss vorher lesen
- 🟠 Ruckler beim Nachladen (Waffe aufnehmen, erstes Zeichnen einer Figur)
  auf der Dreamcast messen
- 🟠 Engine-seitige Modelle nur mit Bounds und Gelenken (~6 MB), Geometrie im PVR-Pfad
- 🟠 Bildbeschreibungen (`idImage`, 2,4 MB) schlanker
- 🟢 ~8 % der Kollisionsteile ohne Area der nächsten Area zuordnen

## Ladezeit

Gemessen in Flycast bis zum Menü: 14 s (vorher 56 s).

`idFile` und minizip lasen über newlib-`FILE` in 1-KB-Stücken, KOS schickte
für jeden Sektor einen eigenen GD-ROM-Befehl (~120 KB/s in Flycast). Jetzt
laufen alle Lesezugriffe auf `/cd` über einen Blockcache
(`dc/sys/dc_discio.cpp`, 128 KB): ausgerichtete Ziele ab Sektorgrenze, damit
KOS per DMA mehrere Sektoren am Stück liest. Kleine verstreute Zugriffe
holen 4 KB, fortlaufende 32 KB. Bis zum Menü: 6,5 MB von der Disc für
5,9 MB Nutzdaten in 318 Lesevorgängen.

- [x] Skripte vorkompiliert (`convert.py scripts`): 21 s → 0,8 s
- [x] Ausgerichtetes Lesen für alle Dateien und pk4: Dateisystem 10 → 3 s,
  Decls 5 → 2 s, Menü 9 → 0,5 s
- 🟠 Auf echter Hardware messen (Flycast emuliert die Laufwerkszeiten nur
  ungefähr)
- [x] `demo_mars_city1`: 182 → 12 s in Flycast. Jede Suche nach einer
  fehlenden Datei listete das Verzeichnis auf. Ein Index auf der Disc
  (`scripts/disc_index.py`, `DCFILES.IDX`) ersetzt die Suche. Partikelgrenzen
  werden einmal statt 1000-mal mit gleichem Ergebnis berechnet.
- 🟠 Rest laut Profil (`make -C dc PROFILE=1`): Entpacken 34 %, CRC 10 %,
  serielle Ausgabe 8 %
- 🟠 Disc-Index statt pk4-Verzeichnis (11.152 Einträge)

## Grafik

- [x] Echte Karten auf dem PVR (`convert.py render`, `dc/sys/dc_world.cpp`):
  Weltgeometrie pro Area als Strips, Licht der Karte mit Lichtbildern und
  Schatten in die Vertices gebacken, Portale und Türen begrenzen die Sicht,
  Figuren mit CPU-Skinning und den vier stärksten Lichtern, Texturen und
  Geometrie nach Bedarf im VRAM. `demo_mars_city1` in Flycast: 9.300
  Dreiecke, 26 ms pro Bild (keine Messung auf echter Hardware)
- [x] Monitore, HUD, PDA, Einblendungen: Die Engine wertet die Materialien
  selbst aus (Farben, Bedingungen, Scrollen), `DrawPicture` gibt jedes Bild
  sofort an den PVR. Schriften mit 4 Bit pro Pixel, 32 KB pro Seite.
- 🟠 GUIs: Stufen mit Alpha-Maske verlieren die Form der Maske (nur ihre
  Stärke bleibt), Videos fehlen
- [x] Effekte über das ganze Bild: Berserk, Doppelsicht nach Treffern und die
  Bilder der Visionen (`ShowView`, `DrawBefore`, `TintScreen`). Die Sicht geht
  dafür erst in eine Textur. Statt in Grau und dann Rot färbt die Vision nur
- [x] Druckwellen und starke Verzerrungen der Partikel (`NoteHaze`, `DrawHaze`,
  abschaltbar mit `r_dcHaze 0`). Messung in [PERFORMANCE.md](PERFORMANCE.md)
- [x] Wasser: was darunter liegt, schwankt (`NoteWater`, `Sway`, abschaltbar mit
  `r_dcWater 0`). Messung in [PERFORMANCE.md](PERFORMANCE.md)
- 🟠 Verzerrung auf Flächen und Modellen: Glasscheiben, Wasserfälle, die
  `vp1`-Flächen der Karten, unsichtbare Marines, das Geschoss der BFG
- 🟠 The Dark Mod: Unschärfe unter Wasser
- [x] Einschusslöcher, Blut und Brandflecken auf Wänden, Böden und Türen
  (`DC_AddDecal`, `MakeDecals`), höchstens 64 gleichzeitig. Messung in
  [PERFORMANCE.md](PERFORMANCE.md)
- [x] Himmel (`DrawSky`, `DrawSkyRoom`): Würfelbilder, und in The Dark Mod der
  Raum mit Sternen, Mond und Wolken hinter `portal_sky`. `wobblesky` steht still
- [x] Strahlen und Sprites (`_BEAM`, `_SPRITE`; `DrawBeam`). Die Demo-Karten
  haben keine, geprüft mit dem Befehl `spawn`
- [x] Wunden auf Figuren (`MakeWounds`, `DrawWound`): höchstens 32, davon 8 je
  Figur, nur auf der getroffenen Seite. Gespeicherte Spiele behalten sie nicht
- [x] Lichtflecken um Lampen (`deform flare`, `DrawFlare`)
- [x] Zweite Fassung eines Materials für `parm7`, zum Beispiel zerstörte Lampen
- 🟢 Bewegte Materialien auf Karte und Gegenständen: Bedingung, Farbe und
  Texturmatrix einer Stufe wertet das Spiel wie am PC aus (`Animate` in
  `dc_world.cpp`), ebenso `deform sprite` und `deform tube`. Damit stimmt das
  Mündungsfeuer. Streifen ab 12 Einzelbildern legt der Konverter als Raster von
  4 × 4 Bildern ab. Braucht ein neu erstelltes Image. Es bleibt bei höchstens
  zwei Stufen je Material.
- [x] Taschenlampe und Mündungsfeuer beleuchten Welt und Figuren
  (`r_dcWorldLight`), Echtzeitschatten der Figuren mit Modifier Volumes
  (`r_shadows`). Messung in [PERFORMANCE.md](PERFORMANCE.md)
- [x] Geschosse, Explosionen und Mündungsfeuer der Gegner beleuchten Wände,
  Boden und Gegenstände (höchstens vier Lichter gleichzeitig)
- [x] Schatten von Türen, Kisten, Regalen und anderen Gegenständen
  (`MeasureThing`, `AddThing`), höchstens sechs gleichzeitig. Messung in
  [PERFORMANCE.md](PERFORMANCE.md)
- 🟡 Relief der Oberflächen (Normal-Maps) im Licht der Taschenlampe, sonst
  im Licht des stärksten Geschosses (`FlushRelief`, `r_dcBump`). Messung in
  [PERFORMANCE.md](PERFORMANCE.md). Offen ist die Bestätigung auf einer
  echten Konsole.
- 🟡 Relief auf nahen Figuren im Licht ihrer stärksten Lampe (`DrawFigures`,
  `r_dcFigureBump`). Messung in `docs/PERFORMANCE.md`, auf der Konsole steht
  sie noch aus
- 🟠 Relief auf Gittern
- 🟠 Schatten im Licht der Taschenlampe: versucht und nicht übernommen. Die
  Schattenkörper der Figuren und Kisten gingen, vom Licht weg verlängert, in
  `PVR_LIST_TR_MOD`, die Dreiecke von `DrawLit` waren dafür markiert. In
  Flycast hat die Liste nichts abgedunkelt, auch nicht mit dem Renderer „Per
  Pixel“ und einem Körper über dem halben Bild; in `PVR_LIST_OP_MOD` waren
  dieselben Körper richtig. Ob die Konsole es kann, ist also offen. Kosten:
  0,7 ms CPU-Zeit und 45 KB Vertex-Speicher (Regal und zwei Zombies). Die
  Lampe sitzt 19 Einheiten unter dem Auge, die Schatten lägen deshalb
  größtenteils hinter den Figuren
- [x] HUD: höchstens zehnmal pro Sekunde neu berechnet, dazwischen aus dem
  Speicher gezeichnet
- 🟡 Vertex-Puffer des PVR: Volle Szenen brauchten bis zu 1,6 MB bei 640 KB
  pro Bild. Jetzt sind es höchstens 698 von 712 KB, mit fester Grenze (siehe
  `PERFORMANCE.md`). Offen ist die Bestätigung auf einer echten Konsole.
  Erster Bericht von einer Konsole mit GDEMU (vermutlich v1.4): Absturz in der
  ersten Zwischensequenz. Nachgemessen: v1.4 schickt bei der Landung des
  Shuttles mindestens 1,2 MB, reserviert waren 512 KB; heute sind es dort
  höchstens 568 von 712 KB. Wahrscheinliche Ursache, noch nicht bestätigt
- [x] Absturz-Bildschirm für die Suche auf echter Hardware, siehe
  [CRASH.md](CRASH.md); Protokolldatei `doom3dc-log.txt` des Creators
- [x] Flackernde, schaltbare und zerstörbare Lampen der Karte ändern ihr Licht
  auch auf Wänden und Gegenständen, siehe [PERFORMANCE.md](PERFORMANCE.md)
- [x] Lampen an beweglichen Dingen (`dcMoved` in `idLight`): Sobald eine Lampe
  ihren Platz aus der Karte verlässt, leuchtet sie wie ein Geschoss auf die
  Umgebung, und ihr eingerechnetes Licht geht aus. Lampen, die erst das Spiel
  erzeugt (Laternen der Wachen, `def_attach`), leuchten immer so. Höchstens
  vier solche Lichter gleichzeitig
- 🟠 Aufwand auf echter Hardware messen; LOD und Strips für statische
  Modelle (liegen als einzelne Dreiecke vor)
- [x] Nebel (`FindFogs`, `FogCorners`): Dichte und Übergang wie am PC, aber je
  Eckpunkt. Der Konverter teilt Flächen an der Oberkante des Nebels. Eine Fläche
  bekommt nur den dichtesten Nebel, wenn mehrere sie treffen
- 🟠 `blendLight` (`fogs/real_fog…` in The Dark Mod, `fogs/glare` in Doom)
- [x] Munitionsanzeige auf Waffen (`DrawSkinGui`)
- 🟢 Videotexturen (RoQ) im Level, derzeit stillgelegt

- [x] Hände und Waffen des Spielers (`d3dc/viewmodels.py`): Texturen bis
  512×512, Normal-Map und Glanz in die Farben gerechnet, Haut mit runden
  Umrissen (Fäuste 724 → 1616 Dreiecke). Kosten: rund 0,1 MB Grafikspeicher
  je Textur, unter 2 ms je Bild
- [x] Dasselbe für NPCs und Gegner, auch für die Varianten aus den Skins:
  Relief für alle, 512×512 für Köpfe und Gegner (NPC-Körper bleiben bei 256),
  Köpfe mit runderen Umrissen (rund 350 → 600 Dreiecke). Das eingerechnete Licht
  kommt von oben, links wie rechts gleich

## Spiel

- [x] Kampf im Licht der Taschenlampe: 20–27 → 30–35 FPS mit einem Zombie direkt
  vor dem Spieler, siehe [PERFORMANCE.md](PERFORMANCE.md)
- [x] Zeichnen naher Figuren: rund 14 % schneller, siehe [PERFORMANCE.md](PERFORMANCE.md)
- 🟠 Kämpfe: Kollisionsabfragen der Bewegung (noch rund 6 %)
- [x] Spiellogik beschleunigt: Posen und Blickrichtung nur einmal pro Bild,
  siehe [PERFORMANCE.md](PERFORMANCE.md)
- 🟠 The Dark Mod: Räume mit vielen Figuren (sieben Gäste: rund 33 FPS, vorher 17)
- [x] Gegner-KI und Waffen auf echten Karten
- [x] Controller (`dc/sys/dc_input.cpp`), Belegung über `bind JOY_…`,
  Pausenmenü auf Start, „New Game“ startet die erste konvertierte Karte
- [x] Tastatur und Maus, abschaltbar, Mausgeschwindigkeit einstellbar
- [x] Einstellungen (Blick umkehren, Tastatur und Maus, Mausgeschwindigkeit)
  auf der VMU (`dc/sys/dc_vmu.cpp`)
- [x] Rumble-Pack (`DC_Rumble`): Schüsse und Treffer, abschaltbar im Pausenmenü
- 🟠 Interaktive Konsole
- [x] PDA mit dem Stick bedienbar
- 🟠 Interaktive Bildschirme im Level im Spielverlauf testen
- [x] Speichern und Laden auf der VMU, im Pausenmenü und im Titelmenü, ein
  Spielstand je Speicherkarte. Von den Schlüsseln der Objekte steht nur im
  Spielstand, was von der Definition abweicht, der Rest ist LZMA-komprimiert
  (`engine/neo/framework/File_Lzma.cpp`, 128 KB Fenster im Videospeicher).
  Demokarten nach einem Rundgang durch alle Abschnitte: 48, 81 und 93 KB,
  eine VMU fasst 100 KB. Größere Karten der Vollversion sind nicht gemessen;
  passt ein Stand nicht, sagt es das Menü und der alte bleibt erhalten.
- 🟠 Speichern dauert im Emulator rund 19 s, davon 14 s Schreiben auf die VMU;
  auf echter Hardware nicht gemessen

## Ton

- [x] Klänge, die schon laufen, behalten ihre Stimme, solange nichts deutlich
  Lauteres kommt. Vorher nahmen sich etwa gleich laute lange Klänge die 6
  Streams gegenseitig weg (Hangar in `mars_city1`: 51 → 31 Starts im Intro)
- [x] `convert.py sounds`: alle Klänge als Yamaha-ADPCM, mono, höchstens
  22,05 kHz, in `dcsound.bnk` (Demo: 1475 Klänge, 99 Minuten, 65 MB)
- [x] `engine/neo/sound/snd_dc.cpp`: die Engine rechnet Lautstärke, Richtung
  und Verdeckung wie bisher, der AICA mischt. Die lautesten Klänge bekommen
  die Stimmen. Kosten: rund 0,2 ms je Bild, kein Mischpuffer im Hauptspeicher
- [x] `dc/sys/dc_sound.cpp`: Klänge über 3 s laufen direkt von der Disc,
  gelesen von einem eigenen Thread. Kurze liegen im Sound-RAM (rund 1,1 MB neben den
  Skriptseiten), die am längsten unbenutzten weichen
- [x] Hall über den DSP des AICA (`dc_reverb.cpp`): 8 Rückkopplungen, 32 KB
  Sound-RAM, keine Rechenzeit der CPU. Missionen mit `efxs/<karte>.efx` geben
  die Räume vor, sonst entscheidet die Raumgröße. `s_dcReverb 0` schaltet ab.
  Fehlt: Test auf echter Hardware
- [x] Beim Wechsel des Kartenteils laufen Dauergeräusche weiter und gehen in
  dieselben des neuen Teils über (`DC_HoldSounds`)
- 🟠 Vollversion: Töne belegen 232 MB (4059 Stück, 1851 davon von der Disc
  gespielt). Alles kommt auf jede Disc, für CD-R wäre eine Auswahl je Karte besser
- 🟠 Laufwerk auf echter Hardware: reichen 1,3 s Vorrat je Stream, wenn die
  Engine gleichzeitig liest?

## Koop am geteilten Bildschirm

Im Hauptmenü unter MULTIPLAYER: Schwierigkeit wählen, los geht es zu zweit.

- [x] Etappe 1: zwei Spieler, zwei Bildhälften, Leben und Munition
- [x] Etappe 2, in Flycast mit zwei Controllern getestet:
  - Jeder behält den Anschluss seines Controllers. Fehlt einer, steht das in
    seiner Bildhälfte. Start öffnet das Menü von beiden aus, jeder spürt nur
    seine eigenen Treffer und Schüsse
  - Wer zuerst über die Grenze eines Kartenteils geht, löst den Wechsel aus, der
    andere kommt mit, auch ein toter (`idSegments::GatherPlayers`)
  - Pausenmenü, „Go to partner“: zum Partner, etwa nach einem verpassten
    Aufzug; es wechselt, wer den Knopf drückt
  - PDA (L + hoch wie allein) für beide, über den ganzen Bildschirm. Immer
    nur einer liest, die Welt steht solange still, auch der Partner. Zu geht
    er mit derselben Taste oder mit Start von beiden. Seine Startseite mit
    Zielen und Videos fehlte ab dem zweiten Öffnen, auch allein: behoben
  - Wer stirbt, kommt mit dem rechten Trigger neben dem Partner zurück und
    behält alles. Sind beide tot, geht es ins Hauptmenü
  - Türen öffnen für beide. Nach einer Zwischensequenz stehen beide zusammen
- [x] Etappe 3, in Flycast auf allen drei Karten der Demo getestet:
  - Jeder hat das HUD des Originals, in drei Vierteln der Größe und an den Rändern
    seiner Bildhälfte (`PlaceHud`). Beide zusammen kosten 2 ms je Bild, weil sie
    abwechselnd und nur halb so oft neu entstehen
  - Aufträge, Tipps, E-Mails, Funksprüche und Schlüssel gehen an beide
  - Speichern und Laden mit beiden Spielern: 3 KB mehr auf der VMU. Größter
    gemessener Stand 84 KB von 100 KB
  - Beide nehmen Gesundheit und Waffen auf die nächste Karte mit
- 🟠 Obere Bildhälfte auf echter Hardware ansehen: in Flycast wird sie grünlich, wo
  viele durchsichtige Schichten übereinander liegen, etwa bei Rauch. Vermutlich
  rundet der Emulator nach jeder Schicht auf 16 Bit, die Konsole erst am Ende
- 🟠 Hangar am Ende des Intros: zu zweit rund 9,5 Bilder pro Sekunde, allein 15
  (vorher 13). Zu zweit war der Grafikspeicher voll, Texturen und Teile der Anzeige
  fehlten; das ist behoben. Messwerte in `docs/PERFORMANCE.md`
- ✅ Zu zweit dachte die Hälfte der Gegner nicht: Ein Schritt umfasst dann zwei Takte,
  die Einteilung nach Taktnummern (`dc_rates.h`) übersprang alle ungeraden. Betroffen
  waren auch das Nachziehen der Waffe und die Taschenlampe, die Gegner weckt
- 🟠 Volle Kämpfe zu zweit: im vollsten Testraum rund 12 statt 9 Bilder pro Sekunde, in
  einem mittleren rund 21. Ein Bild kostet dort noch etwa 45 ms Zeichnen und 45 ms
  Spiellogik, verteilt auf viele kleine Teile (docs/PERFORMANCE.md, „Kämpfe zu zweit“)
- 🟠 Zwei Rüttelpacks und zwei Controller auf echter Hardware testen

## Werkzeuge und Tests

- ✅ Image Creator (`tools/gdicreator`): GDI, CDI und CD-Tracks aus Demo oder
  Vollversion, Fenster und Kommandozeile. GDI und CDI der Demo in Flycast bis ins
  Spiel getestet
- 🟠 Image Creator mit der Vollversion testen: Rückmeldung vom 28.12.2026, Skripte,
  Töne, Texturen und die ersten 16 Karten gingen, dann brach die Lichtberechnung ab
  (zu lange Fläche mit `deform`, behoben). Ganzer Durchlauf steht aus (hier bisher nur Demo-Daten als
  `base/pak000.pk4`: Image und Menü gehen, das Spiel braucht die echten Skripte)
- 🟠 CDI auf CD-R und GDI im GDEMU auf echter Hardware testen
- 🟢 Alle Karten der Vollversion segmentieren und testen

Testdauer in Flycast: ohne Disc 2 s, Demo-Menü ~21 s, Karte ~17 s.
Das Skript beendet Flycast, sobald Erfolg oder Fehler im Log steht.

## Zuletzt

- 🟠 Figuren und Gesichter: Sahen sie früher besser aus? Rückmeldung vom 30.12.2026,
  auf Wunsch zurückgestellt. Bisher verglichen: das Ende des Intros mit dem Stand vor
  dem Koop-Modus (380eb88e). Dort war es viel dunkler, ein Verlust an Gesichtern oder
  Texturen war in den kleinen Bildern nicht zu sehen, abgeschlossen ist der Vergleich
  nicht. Offen: Nahaufnahmen bei gleichem Licht, auch im Spiel. Im Hangar
  verkleinert `ShrinkTextures` einmal eine Textur mit 512 Punkten, weil der
  Grafikspeicher knapp ist; welche, ist nicht geklärt
- 🟠 Direkt nach einem Teilwechsel verkleinert `ShrinkTextures` viele Texturen mit
  256 Punkten, obwohl danach 1,6 bis 1,9 MB Grafikspeicher frei sind
- 🟠 Rückmeldung zu 1.92 abwarten: GDI im MODE und in Demul (Will Fowler), Aufzüge
  auf echter Konsole (Carlos David Cuello)
- 🟠 „Couldn't load default.cfg“ bei der Vollversion: Ursache war `binary.conf` aus
  `game00.pk4` im gemeinsamen Archiv (nachgestellt und behoben, kommt nach 1.92).
  Bestätigung mit der echten Vollversion steht aus
