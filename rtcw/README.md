# Return to Castle Wolfenstein für die Dreamcast

Portierung des Einzelspielers auf Basis des von id Software freigegebenen
Quelltexts (GPL v3) in der Fassung [iortcw](https://github.com/iortcw/iortcw).
Der Code des Spiels liegt in `engine/rtcw/`, alles für die Dreamcast hier.

**Hier sind keine Spieldaten enthalten.** Ausprobiert ist die offizielle
Demo. Umgewandelte Daten und fertige Abbilder gehören weiter id Software:
nicht weitergeben und nicht einchecken.

## Stand

Läuft mit den **16 MB einer unveränderten Dreamcast**, geprüft im Emulator
Flycast:

- alle Karten der Demo (`cutscene1`, `escape1`, `crypt1`) starten und laufen
- Zwischensequenzen, Auftragstext, Laufen, Schießen, Hauptmenü, Wechsel von
  `cutscene1` nach `escape1`, Ende von `escape1`
- Speichern und Laden mit der Memory Card, auch nach dem Aus- und Einschalten

Noch offen:

- **Auf echter Hardware nicht ausprobiert.**
- Meist 20 bis 45 ms je Bild, einzelne über 60 ms, direkt nach dem Laden mehr. Flycast rechnet nicht
  taktgenau, die Konsole kann langsamer sein.
- Ein Level laden dauert mit nachgeahmtem Laufwerk (siehe unten) etwa 50
  Sekunden. Taucht eine Figur zum ersten Mal auf, kann das Bild bis zu 0,3
  Sekunden stehen, am Anfang von `cutscene1` 0,8.
- Die ganze Demo läuft durch, `cutscene1` bis zum Ende von `escape1_5` und
  `crypt1` bis zum Ende von `crypt1_4`, jeweils ohne Neustart. Gespielt hat der
  Autopilot im Emulator, unverwundbar gegen Gegner und auf der leichtesten
  Stufe. Ein Mensch hat sie noch nicht durchgespielt.
- Beim Wechsel in das nächste Level steht das Bild bis zu 2 Sekunden, bevor der
  Ladebildschirm kommt.
- Der Ton ist nur gemessen, nicht angehört.
- Auf einer echten Dreamcast startet das Spiel; das hat ein Tester gemeldet. Im
  Menü ging bei ihm nur der Stick. Die Menüs mit dem Steuerkreuz und die drei
  Belegungen sind seitdem neu und bisher nur im Emulator probiert.
- Ein zweiter Tester kam mit Version 1.8 auf der Konsole nur in die Katakomben.
  Der Grund ist vermutlich `cutscene1`: Dort brauchten manche Bilder mehr Platz
  im Grafikchip, als er hatte (937 von 900 KB). Jetzt sind es 1000 KB, und was
  nicht passt, wird weggelassen. Auf der Konsole ist das noch nicht bestätigt.
- Die Vollversion ist nicht ausprobiert. Ihre Karten müssten erst geteilt
  werden.

### Ton

Jeder Ton spielt auf einem eigenen Kanal des Tonchips, der Hauptprozessor
mischt nichts (`rtcw/sys/rt_sound.c`). Alles ist ADPCM: Musik mit 22 kHz in
Stereo, von der Disc mit gut zwei Sekunden Vorrat. Effekte und Sprache kommen
aus der Richtung, in der sie passieren. Der Tonchip hat nur 2 MB, deshalb
bekommt 22 kHz nur, was hörbare Höhen hat, der Rest 11 oder 8. Was nicht
hineinpasst, wird beim ersten Abspielen gelesen.

### Lesen von der Disc

Ein echtes Laufwerk braucht für jeden Sprung an eine andere Stelle viel länger
als zum Lesen. Deshalb gilt:

- `convert.py` legt die Dateien in der Reihenfolge ab, in der das Spiel sie
  öffnet (`rtcwdata/order.py`), und das Verzeichnis des Archivs wird nur beim
  Start gelesen.
- Im Spiel liest ein eigener Thread Musik, Töne und Bewegungen. Ein Ton beginnt,
  sobald er da ist; eine Figur behält bis dahin ihre Haltung.
- `make -C rtcw dc DISC=1` macht das Lesen in einem Emulator so langsam wie auf
  einem Laufwerk (150 ms je Sprung, 1 MB/s, geschätzt). Emulatoren lesen sonst
  ohne Wartezeit, und solche Hänger fallen dort nicht auf.

### Geteilte Karten

Ganz passen `escape1` und `crypt1` nicht in 16 MB. `convert.py` zerlegt sie in
fünf und vier Teile (`escape1_2`, `crypt1_2`, …). Am Übergang lädt das Spiel
einige Sekunden; Gesundheit, Waffen, Munition und erfüllte Ziele bleiben.

- Zurück in den vorigen Teil geht es nicht.
- Gegner folgen nicht in den nächsten Teil.
- Der dritte Teil von `crypt1` endet erst, wenn das Tagebuch gefunden ist.

Wo geschnitten wird, steht in `LEVELS` in `rtcw/tools/rtcwdata/split.py`.

## Bauen

Gebraucht werden KallistiOS, `genisoimage`, Python 3 mit numpy und Pillow und
die Demo, zum Beispiel vom [Internet Archive](https://archive.org/details/WolfSPDemo).

```sh
source $KOS_BASE/environ.sh
make -C rtcw dc -j4

# 1. das Archiv aus dem Installationsprogramm der Demo holen; es heißt danach
#    nach seiner Nummer, zum Beispiel 012.pk3: das mit den meisten Dateien
python3 -I rtcw/tools/unwise.py Wolf_SPDemo.exe demo
mkdir -p demo/demomain && mv demo/NUMMER.pk3 demo/demomain/pak0.pk3
# 2. Daten umwandeln (ein bis zwei Minuten)
python3 -I rtcw/tools/convert.py demo/demomain/pak0.pk3 daten/demomain/pak0.pk3
# 3. Abbild bauen, wahlweise mit einem Befehl für den Start
rtcw/tools/make-disc.sh daten abbild
rtcw/tools/make-disc.sh daten abbild "+spmap escape1"
```

`abbild/disc.gdi` startet in Flycast ohne besondere Einstellungen.

## Steuerung

In den Menüs:

| Taste | Wirkung |
|---|---|
| Steuerkreuz | von Eintrag zu Eintrag springen, der gewählte hat einen goldenen Rahmen; links/rechts verstellt Regler und Auswahlen |
| A, R | bestätigen |
| B | eine Ebene zurück |
| Start | im Titel wie A, im Spiel das Menü schließen |
| Stick | stattdessen einen Zeiger bewegen |

Im Spiel, Belegung „Standard“:

| Taste | allein | mit gehaltenem L |
|---|---|---|
| Stick | umsehen | umsehen |
| Steuerkreuz hoch | vorwärts | sprinten |
| Steuerkreuz runter | rückwärts | Notizbuch |
| Steuerkreuz links/rechts | seitwärts, mit gehaltenem A zur Seite lehnen | Gegenstand wählen |
| R | schießen | zweite Funktion der Waffe |
| L kurz drücken | nächste Waffe | |
| A | benutzen | treten |
| B | nachladen | vorige Waffe |
| X | springen | Fernglas, solange gehalten |
| Y | ducken | Gegenstand benutzen |
| Start | Menü, Zwischensequenz überspringen | Menü |

Unter „Controls“ (im Titel bei „Options“, im Spiel im Menü) stehen alle Tasten.
Dort wählt man auch die Belegung („Standard“, „Buttons A B X Y move“: laufen mit
den vier Knöpfen, „Stick moves“: laufen und drehen mit dem Stick), wie schnell
man sich umsieht, ob hoch und runter vertauscht sind und ob die Zielhilfe an ist
(„Aim Help“, `rtcw/sys/rt_aim.c`): Nahe an einem sichtbaren Gegner wird der
Blick langsamer und zieht leicht zu ihm hin. Wer den Stick länger ganz zur Seite
drückt, dreht sich schneller. Diese Einstellungen
und die Lautstärke kommen auf die Memory Card (2 Blöcke); „Defaults“ setzt sie
zurück. Die Seite entsteht beim Umwandeln der Daten: Für ein älteres Image muss
der Creator noch einmal laufen.

Spielstände bekommen ihren Namen von selbst: Level und Nummer, etwa
`escape1_4_1`.

Das Fernglas geht nur, wenn man eines hat; in `crypt1` ist es von Anfang an
dabei. Die Belegung steht in `rtcw/sys/rt_pad.c`. Wie laut Musik und Effekte
sind, stellt man im Menü unter „System“ ein.

Für Tests und Videos gibt es einen Autopiloten (`rtcw/sys/rt_auto.c`): Der
Schritt `auto X Y X Y ...` in einem Testskript lässt die Figur diese Punkte
ablaufen und auf sichtbare Gegner schießen. Der Schritt `tour` spielt von Level
zu Level; die Wege durch die ganze Demo stehen in `rtcw/tools/tour.txt`. Im
normalen Spiel ist er aus. Auf dem PC, schneller als in Echtzeit:

```bash
cd daten && RT_FAST=33 RT_FRAMES=12000 RT_STEPS="150:tour
$(cat ../rtcw/tools/tour.txt)
" ../build/rtcw/host/rtcw +set g_gameskill 0 +spdevmap crypt1 | grep TOUR
```

Eine Maus geht auch.

## Spielstände

Ein Stand braucht je nach Karte 16 bis 44 Blöcke. Das Spiel packt ihn und
schreibt ihn im Hintergrund, in den Pausen zwischen den Bildern; das dauert
mehrere Sekunden. **Erst ausschalten,
wenn oben „Saved on memory card“ steht**, sonst ist dieser Stand verloren.
Ist die Karte voll, weichen ältere automatische Stände.

## Für die Entwicklung

- Der Grafikchip hat für die Eckpunkte eines Bildes nur so viel Platz, wie
  `TA_KB` in `rtcw/sys/rt_pvr.c` angibt. Flycast kennt diese Grenze nicht.
  `make -C rtcw dc CHECK=1 OUT=../build/rtcwcheck` schreibt den Bedarf ins
  Protokoll (`[TA]`) und füllt den Speicher beim Start mit Müll, wie ihn eine
  Konsole nach einem anderen Programm hat.
- Eine echte Konsole hält bei einer Zahl von vier Byte an einer Adresse an, die
  nicht durch vier teilbar ist; Flycast läuft weiter. Zum Suchen:
  `make -C rtcw dc ALIGN=1 OUT=../build/rtcwalign`, in Flycast mit
  `Dreamcast.RamMod32MB=yes` starten und nach `[ALIGN]` suchen. Eine Zeile zu
  `rt_align.cpp` kommt immer: der Beweis, dass die Prüfung arbeitet.
- `make -C rtcw host` baut dieselbe Engine für Linux (32 Bit). Sie rechnet die
  Bilder in Software und schreibt sie als Dateien: `RT_FRAMES`, `RT_SHOT`,
  `RT_SHOTDIR`, `RT_STEPS`, `RT_SOUND`, `RT_SAVES` in `rtcw/sys/`.
- `make -C rtcw dc WATCH=300` meldet alle 300 ms, wo das Programm gerade ist,
  `WATCH=7` misst, wo die Zeit bleibt. Beides wertet
  `rtcw/tools/where.py` aus.
- Wohin der Speicher ging: Töne liegen im Speicher des Tonchips, selten
  Gelesenes (Bewegungen, Licht, Texte der Shader) in dem des Grafikchips. Das
  Spiel meldet mit `[RT]`, wie viel frei ist; am engsten ist `escape1_3`.
- Änderungen an der Engine stehen hinter `RTCW_PORT`, sofern sie sich trennen
  ließen.
