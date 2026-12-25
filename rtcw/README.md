# Return to Castle Wolfenstein für die Dreamcast

Portierung des Einzelspielers auf Basis des von id Software freigegebenen
Quelltexts (GPL v3) in der Fassung [iortcw](https://github.com/iortcw/iortcw).
Der Code des Spiels liegt in `engine/rtcw/`, alles für die Dreamcast hier.

**Hier sind keine Spieldaten enthalten.** Ausprobiert ist die offizielle
Demo. Umgewandelte Daten und fertige Abbilder gehören weiter id Software:
nicht weitergeben und nicht einchecken.

## Stand

Geprüft im Emulator Flycast, mit **32 MB Hauptspeicher**:

- alle drei Karten der Demo (`cutscene1`, `escape1`, `crypt1`) laden in etwa
  4 bis 7 Sekunden und laufen
- Zwischensequenzen, Auftragstext, Laufen, Aufnehmen, Schießen, Nachladen,
  Hauptmenü, Menü im Spiel, Wechsel von `cutscene1` nach `escape1`
- Speichern und Laden mit der Memory Card, auch nach dem Aus- und Einschalten

Noch offen:

- **Auf echter Hardware nicht ausprobiert.** Nötig ist eine Konsole mit 32 MB;
  mit den normalen 16 MB startet es nicht.
- 30 bis 70 ms je Bild, bei Schüssen in `crypt1` bis etwa 120 ms. Flycast
  rechnet nicht taktgenau, die Konsole kann langsamer sein.
- Der Ton ist nur gemessen, nicht angehört. Musik und Sprache sind 11 kHz mono.
- Der Controller ist nicht von Hand getestet, die Tests drücken Tasten über
  ein Skript. Längere Kämpfe und ein kompletter Durchlauf fehlen.
- Treten, Zoom, Gegenstände und Notizbuch liegen auf keiner Taste.
- Die Vollversion ist nicht ausprobiert.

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
# 2. Daten umwandeln (etwa eine Minute)
python3 -I rtcw/tools/convert.py demo/demomain/pak0.pk3 daten/demomain/pak0.pk3
# 3. Abbild bauen, wahlweise mit einem Befehl für den Start
rtcw/tools/make-disc.sh daten abbild
rtcw/tools/make-disc.sh daten abbild "+spmap escape1"
```

`abbild/disc.gdi` startet in Flycast, wenn dort der erweiterte Speicher
eingeschaltet ist (`Dreamcast.RamMod32MB=yes`).

## Steuerung

| Taste | im Spiel | im Menü |
|---|---|---|
| Stick | umsehen | Zeiger bewegen |
| Steuerkreuz | laufen | |
| R | schießen | |
| L | nächste Waffe | |
| A | benutzen | klicken |
| B | nachladen | zurück |
| X | springen | |
| Y | ducken | |
| Start | Menü, Zwischensequenz überspringen | zurück |

Eine Maus geht auch.

## Spielstände

Ein Stand braucht je nach Karte 17 bis 85 Blöcke. Das Spiel packt ihn und
schreibt ihn im Hintergrund, das dauert mehrere Sekunden. **Erst ausschalten,
wenn oben „Saved on memory card“ steht**, sonst ist dieser Stand verloren.
Ist die Karte voll, weichen ältere automatische Stände.

## Für die Entwicklung

- `make -C rtcw host` baut dieselbe Engine für Linux (32 Bit). Sie rechnet die
  Bilder in Software und schreibt sie als Dateien: `RT_FRAMES`, `RT_SHOT`,
  `RT_SHOTDIR`, `RT_STEPS`, `RT_SOUND`, `RT_SAVES` in `rtcw/sys/`.
- `make -C rtcw dc WATCH=300` meldet alle 300 ms, wo das Programm gerade ist,
  `WATCH=7` misst, wo die Zeit bleibt. Beides wertet
  `rtcw/tools/where.py` aus.
- Änderungen an der Engine stehen hinter `RTCW_PORT`, sofern sie sich trennen
  ließen.
