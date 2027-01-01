# Medal of Honor: Allied Assault für Dreamcast (inoffiziell, in Arbeit)

Liest die Originaldaten deiner eigenen Kopie oder der frei erhältlichen
Einzelspieler-Demo und zeigt sie auf der Dreamcast.

> **Keine Spieldaten enthalten.** Das Repository enthält nur Programm und
> Konverter. Demo, umgewandelte Dateien und Disc-Images gehören Electronic Arts
> und dürfen nicht weitergegeben werden. `out/` und `build/` sind von git
> ausgeschlossen.

## Stand

Meilenstein 4: Effekte, Anzeigen und Menü. Die Mission
läuft in Flycast vom Start bis zur Tafel „Mission complete“; gespielt hat sie dabei ein
Testspieler, der nicht sterben kann (siehe „Messwerte“). Server, Skripte und Gegnerlogik von
[OpenMoHAA](https://github.com/openmoh/openmohaa) (GPL 2 oder neuer) arbeiten
auf der Dreamcast, Bild und Ton dazu sind eigener Code. Getestet in
Flycast mit der Karte der Demo (`m3l3`), noch nicht auf echter Hardware.

| Teil | Stand |
|---|---|
| Welt, gekrümmte Flächen, Gelände, Lightmaps, Nebel | ✅ |
| Statische Modelle (`.tik`/`.skd`) mit ihrem Licht | ✅, das ältere `.skb` fehlt |
| Skripte der Karte, Auslöser, Ziele, Fundstücke | ✅ |
| Bewegliche Kartenteile (Mauern, die zerbrechen) | ✅, Türen kommen in der Demokarte nicht als Kartenteile vor |
| Spielerbewegung und Kollision der Engine | ✅ |
| Soldaten, Fahrzeuge, Waffen, Gegenstände | ✅, mit dem Skelett und den Bewegungen des Spiels |
| Waffe und Hände in der Ich-Ansicht | ✅ |
| Effekte (Mündungsfeuer, Einschläge, Explosionen, Rauch, Wasser) | ✅, vereinfacht: höchstens 320 Teilchen und 48 Einschusslöcher |
| Anzeigen (Gesundheit, Munition, Kompass mit Ziel, Zielfernrohr, Meldungen) | ✅ |
| Titelbild, Einsatzbefehl, Pausenmenü mit Zielen, Neustart | ✅, der Neustart lädt alles neu von der Disc |
| Schüsse, Einschläge, Schritte | ✅, als ADPCM im Speicher des Soundchips |
| Stimmen, Musik, Umgebungsgeräusche | ✅, laufen beim Spielen von der Disc, höchstens 4 Stimmen zugleich |
| Statistik am Ende der Mission | ✅ |
| Speichern auf der Memory Card, Checkpoints | ✅, eine Stelle je Karte, 120 bis 220 Blöcke (siehe „Speichern“), nur allein |
| Untertitel | ✅, abschaltbar |
| Karten der Vollversion (BSP-Version 19) | fehlt |

## Bauen

Am einfachsten mit dem [Creator](../tools/gdicreator/README.md): Er lädt die
Demo, prüft sie und schreibt das Disc-Image, ohne Compiler.

```sh
python tools/gdicreator/gdicreator.py --mohaa ZIEL --gdi
```

Zum Entwickeln:

```sh
# 1. Demo entpacken (die CAB-Dateien des Installers), z. B. mit unshield
unshield -d mohaa-demo x data1.cab
# 2. umwandeln: Python 3, numpy, Pillow, miniaudio
make -C mohaa data DEMO=$PWD/mohaa-demo
# 3. auf dem PC 600 Spielschritte prüfen (braucht g++-multilib, 32 Bit)
make -C mohaa check
# 4. Programm und lokales Disc-Image (KallistiOS, genisoimage)
source $KOS_BASE/environ.sh && make -C mohaa disc
# 5. das Programm für den Creator
make -C mohaa creator
```

Welche Dateien, Figuren und Waffen die Karte braucht, steht in
`tools/mohdata/m3l3.txt`; `make -C mohaa names` erneuert die Liste.

| Eingabe | Funktion |
|---|---|
| Analogstick | Umsehen |
| Y / A / X / B | Vor, zurück, links, rechts |
| R / L | Feuer / Zielfernrohr oder zweites Feuer |
| Steuerkreuz oben / unten | Springen / ducken |
| Steuerkreuz links | Benutzen |
| Steuerkreuz rechts | Nächste Waffe, gehalten: nachladen |
| START | Menü: Ziele, Blickrichtung, Tempo, Lautstärke, Musik, Untertitel, Tastenbelegung, speichern, laden, Neustart |
| Y vor dem Start | Weiter mit dem Spielstand der Memory Card |

In den Menüs wählt das Steuerkreuz oder der Analogstick, A bestätigt, B geht zurück.
Allein spielt jeder angeschlossene Controller, egal in welchem Anschluss. Zu zweit gehört
der im vorderen Anschluss (A vor B vor C vor D) Spieler 1.

## Speichern

Gespeichert wird überall, solange der Spieler lebt. Wer mit weniger als 50 von 100 Gesundheit
gespeichert hat, spielt nach dem Laden mit 50 weiter, sonst könnte man an einem Checkpoint festhängen. Die Checkpoints setzt das
Skript der Mission; sie liegen nur im Speicher, auf die Karte kommt ein Stand nur
über das Menü. Nach einer Niederlage führt START zum letzten davon zurück.

Der Stand ist der des Originals (`Archiver`), 1,2 MB in 280.000 Feldern. Fast alle
sind wie beim letzten Objekt derselben Art: `sys/moh_pack.h` vergleicht damit und
packt sie auf 58 bis 74 KB, nach dem Dorf auf 95 bis 110 KB. Eine leere Memory Card
fasst 200 Blöcke (100 KB): Ab der Kirche kann ein Stand zu groß für sie sein, dann sagt das
Spiel, wie viele Blöcke fehlen. Die Checkpoints im Speicher haben diese Grenze nicht. In Flycast dauert das Speichern 1,7 s, das Laden 2,2 s,
dazu etwa 10 s für die Karte, während das Spiel weiterläuft. Geladen wird ohne
Neustart, die Disc liest nur die Wege der Gegner. Deshalb liegen diese ungepackt
in `pak0.pk3` (`tools/mohdata/paths.py`): Entpackt und gepackt zugleich passen sie
nicht in den Speicher. Reicht er zum Packen nicht, geben die Bewegungen der Figuren
für einen Moment ihren Platz her.

Ein Stand gilt nur für dieselben Daten: Nach einer neuen Umwandlung mit anderen
Dateien nimmt das Spiel ihn nicht mehr. `MOH_SAVE=n` und `MOH_LOAD=n` speichern und
laden im PC-Test beim Schritt n, `: checkpoint`, `: back`, `: save` und `: load` in
`walk.txt` auf der Dreamcast.

Blickrichtung, Tempo, Lautstärke, Musik und Untertitel stehen in einer eigenen Datei
(`MOHAA_CONFIG`, 2 Blöcke), für die Mission und Spearhead gemeinsam, das Tempo und die
Blickrichtung in Spearhead für jeden Spieler. Geschrieben wird sie von selbst, wenn sich beim
Schließen des Menüs etwas geändert hat, gelesen beim Start. Mit `walk.txt` bleibt sie unbenutzt.

## Was nur eine echte Konsole anhält

Der Prozessor der Dreamcast hält an, wenn eine Zahl von vier Byte an einer Adresse liegt,
die nicht durch vier teilbar ist. Flycast macht dort weiter. So suchen:

```sh
make -C mohaa -f game.mk dc ALIGN=1 OUT=../build/mohalign
mohaa/tools/disc.sh build/mohalign/dc/mohgame.elf out/mohaa build/mohalign/disc walk.txt
CONFIG=config:Dreamcast.RamMod32MB=yes mohaa/tools/tour.sh build/mohalign/disc/disc.gdi build/mohalign/run 300
grep -a ALIGN build/mohalign/run/log.txt
```

Eine Zeile zu `moh_align.cpp` selbst kommt immer, sonst hat die Prüfung nicht gearbeitet.
Sie meldet nur Stellen, an denen das Spiel vorbeikommt. Bis Version 1.8 las es beim Laden
Figuren (`skelSurface_t`, `boneFileData_t`) an solchen Adressen.

Zwei weitere Unterschiede ahmt ein eigener Bau nach: Speicher ist auf der Konsole anfangs nicht
leer, und ein Laufwerk liest manchmal nicht. Mit `MOH_DIRTY` ist jeder neue und jeder freigegebene
Speicher mit Zahlen gefüllt, mit `MOH_BADDISC=15` schlägt etwa jede siebte Lesung fehl:

```sh
make -C mohaa -f game.mk dc OUT=../build/mohdirty EXTRA="-DMOH_DIRTY -DMOH_BADDISC=15"
```

`[stack]` im Protokoll nennt, wie viel vom Stapel jedes Threads nie benutzt wurde. Beim Laden
gekrümmter Flächen waren es bis Version 1.91 nur 5,5 KB, jetzt 110 KB. Misslingt eine Lesung, fragt
das Spiel bis zu 5 s lang noch einmal, Stimmen und Musik nur zweimal.

Bleibt das Spiel stehen, zeigt es einen blauen Bildschirm mit der Stelle, dem letzten Ladeschritt
und der zuletzt gelesenen Datei. Hängt nur das Bild, auch beim Laden: START + unten + X + Y eine
Sekunde halten. Ein Foto davon genügt für die Suche, siehe [docs/CRASH.md](../docs/CRASH.md).

## Spearhead: mehrere Spieler an einer Konsole

Aus der freien Mehrspieler-Demo von Spearhead: die Karten Malta und
Druckkammern für zwei Spieler mit geteiltem Bild. Jeder gegen jeden,
Teams, auf Druckkammern auch Tauziehen („Tug of War“). Bots gibt es nicht.

```sh
python tools/gdicreator/gdicreator.py --spearhead ZIEL --gdi     # lädt die Demo
make -C mohaa spearhead DEMO=~/spearhead-demo                    # oder zum Entwickeln
make -C mohaa disc DATA=../out/spearhead
```

Das Programm ist dasselbe. Liegt `games.txt` auf der Disc, fragt es nach
Karte, Spielart und Spielerzahl:

```
map dm-mp_malta_dm Malta
kind 1 Free for all
set timelimit 10
```

Jede Karte liegt mit `briefing.565`, `map.dat`, `map.tex` und `sounds.dat` in
einem Ordner ihres Namens (`-` statt `/`). `# Karte Spielart Spieler` als erste
Zeile von `walk.txt` wählt für Testdiscs aus. Auf dem PC:

```sh
MOH_PLAYERS=2 build/mohaa/host/mohgame 3000 +set dedicated 1 +set com_target_game 1 +set com_target_demo 1 \
    +set g_gametype 5 +set sv_maxclients 2 +set fs_basepath out/spearhead +map obj/mp_druckkammern_tow
```

Damit die Karten in 16 MB passen, ist für sie manches anders als bei der Mission:

- Wände, die Spearhead in kleine Stücke zerlegt, werden wieder zusammengefügt.
  Krümmungen haben weniger Stufen.
- Jede Seite hat eine Figur (US-Armee, Wehrmacht). Die Waffen der Briten und
  der Russen fehlen, denn nur deren Figuren bekämen sie.
- Der Film am Rundenende von Druckkammern mit den Offizieren fehlt, samt ihren Figuren.
- Wände, denen man oft nahe kommt, haben ihre volle Größe (bis 512 Punkte), was kaum
  jemand sieht, nur 32. `fit()` in `convert.py` verteilt den Videospeicher nach
  `*.looks`: wie oft eine Textur aus allen begehbaren Orten welche Größe bräuchte.
- Reicht der Platz für die Eckpunkte nicht oder braucht ein Bild länger als
  32 ms, rückt der Nebel näher.
- Hat sich eine Kamera kaum bewegt, zeigt jedes zweite Bild die Wände des
  vorigen noch einmal (`drawAgain`). Sie sind mit Rand gesammelt, damit nichts fehlt.

`EXTRA=-DMOH_COMPARE=1` schaltet das alle 16 Bilder ab und wieder an und druckt
beide Zeiten. So sind sie vergleichbar, zwei Läufe sind es nicht: Druckkammern
18,3 ms ohne und 17,4 ms mit, Malta 19,3 und 18,7 ms. Verdeckte Wände mit einem
groben Tiefenbild wegzulassen kostete zu zweit mehr, als es sparte.

Flycast 2.7, zwei Spieler, die von selbst umhergehen und schießen (`: run` in `walk.txt`):

| | Malta | Druckkammern |
|---|---:|---:|
| Laden | 7,0 s | 9,3 s |
| Bilder je Sekunde | 30 | 30, höchstens 4 von 300 zu spät |
| Speicher frei | 3,3 MB | 1,4 MB |

Die `*.looks` entstehen auf dem PC (`sys/moh_look.cpp`), etwa eine Minute je Karte:

```sh
MOH_LOOK=out/spearhead/dm-mp_malta_dm/map.dat MOH_PLAYERS=2 build/mohaa/host/mohgame 5 +set dedicated 1 +set com_target_game 1 \
    +set com_target_demo 1 +set g_gametype 1 +set sv_maxclients 2 +set fs_basepath out/spearhead +map dm/mp_malta_dm > look.txt
PYTHONPATH=mohaa/tools python3 -m mohdata.looks out/spearhead/full dm/mp_malta_dm look.txt
```

`map.dat` muss dafür mit demselben Stand von `convert.py` und den Namenslisten gebaut sein.

Mehr als zwei Spieler sind nicht vorgesehen: Zu viert waren es etwa 24 und 17
Bilder je Sekunde.

Noch niemand hat eine ganze Runde mit Menschen gespielt oder den Ton angehört.

## Messwerte

Flycast 2.7, Karte `m3l3`, mit eingeschaltetem Messprofil.

| | |
|---|---:|
| Laden bis zum Spielbeginn | 13,1 s |
| Programm (Code, Daten, BSS) | 3,6 MB |
| Belegter Speicher | 11,7 MB beim Start, 12,6 MB am Ende der Mission, von 12,9 MB |
| Töne im Speicher des Soundchips | 333 Töne, 1,72 MB, dazu 0,14 MB für das, was von der Disc kommt |
| Stimmen und Musik auf der Disc | 732 Stimmen (11 Minuten), 5 Musikstücke, 21 MB |
| Videospeicher nach dem Laden (mit 2 × 1,44 MB für Eckpunkte) | 40 KB frei |
| Ein Spielschritt (20 je Sekunde) | auf dem Weg ins Dorf 5 bis 10 ms, im Dorf und am Ende 20 bis 50 ms |
| Ein Bild | etwa 9 bis 17 ms, in dichten Kämpfen bis 28 ms |
| Bilder je Sekunde | fest 30, ab dem Dorf in Kämpfen 20 bis 27, einzelne kurz darunter |

Das Bild kommt immer nach zwei Bildschirmbildern. Ist eins schnell fertig, fängt
das nächste bis zu 12 ms früher an, so gleichen sich Bilder mit und ohne
Spielschritt aus. Was zu spät ist, dauert länger; `late` in der Ausgabe zählt es
(nur mit `walk.txt` und ohne `: film`, denn die Ausgabe selbst kostet Zeit). Ferne Modelle und Figuren haben weniger Dreiecke,
was hinter Wänden steht, wird nicht gezeichnet (8 Sichtproben je Bild). Fehlt
Platz für das Licht einer Wand, bekommt sie das Licht ihrer Ecken. Auf echter
Hardware ist das alles noch nicht gemessen.

Der Speicher ist knapp, denn im Lauf der Mission kommen Gegner, Skripte und Modelle dazu
(etwa 0,9 MB). Zwei Dinge hält das Programm deshalb sparsamer als OpenMoHAA: Statt eines
Skeletts für jede Figur gehen 48 Skelette reihum (`TIKI_GetSkeletor` in
`tiki/tiki_cache.cpp`, am Ende der Mission 550 KB weniger), und die 22.575 Wege der Gegner
nennen nur noch ihr Ziel; Anfang, Ende und Richtung ergeben sich aus den Wegpunkten
(`PATHWAY_START` in `fgame/navigate.h`, 700 KB weniger). Vorher war der Speicher nach fünf
Minuten im Dorf voll.

Die Skripte und Gegner fordern in jedem Schritt Hunderte kleiner Stücke Speicher an. Während
gespielt wird, kommen sie aus Seiten mit gleich großen Stücken (`sys/moh_small.cpp`) statt
aus `malloc` von KallistiOS, das jedes Mal eine Sperre nimmt. Ein Schritt im Dorf braucht
damit ein Drittel weniger Zeit.

Die Bewegungen teilen sich einen festen Platz von 288 KB: Ist er voll, wirft das Programm die am längsten nicht benutzten weg
und liest sie bei Bedarf wieder.

Ein echtes Laufwerk braucht für jeden Sprung an eine andere Stelle viel länger als
zum Lesen, Emulatoren lesen ohne Wartezeit. `make -f game.mk dc EXTRA=-DMOH_DISC`
ahmt das nach (150 ms je Sprung, 1 MB/s, geschätzt), `[disc]` in der Ausgabe zählt
Sprünge und Wartezeiten. Damit lädt die Mission in 37 s; vorher sprang das Spiel für
jede der 700 Dateien zum Verzeichnis des Archivs und zurück, 1100-mal, und war nach
über einer Minute noch nicht mit der Karte fertig. Das Verzeichnis bleibt jetzt beim
Laden im Speicher (`sys/moh_disc.cpp`).
Fehlt im Spiel eine Bewegung, behält die Figur ihre letzte Haltung, bis der Faden der
Stimmen sie gelesen hat (`MOH_Posture` in `sys/moh_anim.cpp`). Das Spiel wartet nur
noch, wenn eine Figur zum ersten Mal auftaucht. Auf dem PC schreibt `MOH_DISCLOG=datei`
jeden Zugriff auf.

Stimmen und Musik liest ein eigener Faden in Stücken von 8 und 14 KB und schreibt
sie per DMA in Ringe im Speicher des Soundchips (`sys/moh_stream.cpp`). In Flycast
kostet das keine messbare Zeit. Eine echte Disc muss dafür aber öfter den Lesekopf
bewegen, auch zwischen den Bewegungen der Figuren. Das ist noch nicht gemessen.

Werkzeuge: `tools/tour.sh` spielt eine Test-Disc in Flycast und macht Bilder,
mit `SOUND=1` nimmt es auch den Ton auf, mit `VIDEO=1` das Bild als Film.
`tools/steady.py` setzt die Bilder des Films an ihre Zeit im Spiel (`: film` in
`walk.txt` schreibt sie unten ins Bild), ohne die Aussetzer der Aufnahme.
Das Spiel spielt dabei von selbst nach den Schritten in `walk.txt` auf der Disc
(gehen, zielen, kämpfen; siehe `sys/moh_walk.h`). Auf dem PC nimmt `mohgame` sie
aus der Datei in `MOH_WALK`, `MOH_ANIMS` setzt dort den Platz der Bewegungen in
Bytes. Der PC hat keinen Ton und meldet jedes Tonende nach einer Sekunde, damit Skripte
weitergehen, die darauf warten (Sprengladung). `: to` geht auf den Wegen der Gegner zu einem
Punkt oder einer Figur (`sys/moh_route.cpp`), `: press` benutzt, was dort steht, `: shoot`
schießt, bis es zerstört ist: So spielt sich die ganze Mission von selbst. `EXTRA=-DMOH_SOUNDLOG` nennt jeden Ton.
`make -f game.mk dc EXTRA=-DMOH_SAMPLE=540` misst, wo die Rechenzeit bleibt,
`tools/samples.py` wertet es aus.

Bekannte Einschränkungen: Der Himmel wird nur ohne Nebel gezeichnet. Laub und
Zäune haben harte Kanten. Die Beleuchtung ist für Fernseher aufgehellt
(`GAMMA` im Konverter).

Die Dateiformate stehen in [docs/FORMAT.md](docs/FORMAT.md).
