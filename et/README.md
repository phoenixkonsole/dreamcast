# Wolfenstein: Enemy Territory für die Dreamcast

Portierung auf Basis des von id Software und Splash Damage freigegebenen
Quelltexts (GPL v3), mit **geteiltem Bildschirm für bis zu vier Spieler an einer
Konsole**. Der Code des Spiels liegt in `engine/et/`, Änderungen daran stehen
unter `ET_PORT`; alles für die Dreamcast liegt hier.

**Hier sind keine Spieldaten enthalten.** Umgewandelte Daten und fertige
Abbilder gehören weiter id Software und Splash Damage: nicht weitergeben und
nicht einchecken.

## Welche Daten

Für die PC-Demo, den Mehrspieler-Test vom April 2003 mit der Karte „Fuel Dump“,
fand sich keine direkte Quelle zum Herunterladen mehr. Der Image Creator nimmt
deshalb das **vollständige Spiel 2.60b**, das Splash Damage kostenlos anbietet
(276 MB). Es hat alle sechs Karten: Seawall Battery, Fuel Dump, Gold Rush,
Siwa Oasis, Würzburg Radar und Rail Gun. Wer den Ordner der Demo noch hat, kann
ihn angeben; das ist nicht ausprobiert, die Demo lag hier nicht vor.

## Stand

Läuft mit den **16 MB einer unveränderten Dreamcast**, geprüft im Emulator
Flycast:

- alle sechs Karten starten mit vier Spielern
- eigenes Menü: Karte, Spielerzahl, Spielzeit, Eigenbeschuss, Drehtempo,
  Blickrichtung, Lautstärke und eine Seite mit der Tastenbelegung
- Beitreten mit Start mitten im Spiel, Verlassen über das Menü; das Bild teilt
  sich dabei neu: ganz, zwei Hälften, vier Viertel
- jeder Spieler hat eigenes Menü (Seite, Klasse, Waffe, Einstiegspunkt, Ziele),
  eigene Anzeigen und eine eigene Punktetafel
- mehrere Kartenwechsel nacheinander ohne Speicherverlust

Noch offen:

- **Auf echter Hardware nicht ausprobiert.**
- **Mit mehreren Spielern langsam.** Gemessen in Flycast, das nicht taktgenau
  rechnet; die Konsole kann langsamer sein:

  | Spieler | Bilder pro Sekunde |
  |---|---|
  | 1 | etwa 12 bis 30 |
  | 2 | etwa 7 bis 11 |
  | 3 und 4 | etwa 4 bis 8 |

  Direkt nach dem Laden ist es noch langsamer.
- Eine Karte zu laden dauert mit den nachgeahmten Wartezeiten eines echten Laufwerks (`make DISC=1`: 150 ms je
  Sprung, 1 MB je Sekunde) etwa 75 bis 90 Sekunden. In Version 1.7 waren es rund vier Minuten. Im Spiel stockt das Bild
  kurz, wenn eine Bewegung zum ersten Mal vorkommt.
- Auf einer echten Konsole ist es nicht getestet. Bis Version 1.8 las es im Spiel eine Farbe als
  Vier-Byte-Zahl an einer Adresse, die nicht durch vier teilbar ist: Dort hält die SH-4 an, Flycast nicht.
  `make -C et ALIGN=1 OUT=../build/etalign` meldet solche Stellen (`sys/et_align.cpp`, Flycast mit
  `Dreamcast.RamMod32MB=yes`, im Protokoll nach `[ALIGN]` suchen). Alle sechs Karten sind so durchlaufen.
- Mit mehreren Spielern fallen entfernte Teile der Karte weg, und Modelle sind
  gröber; auch Äste und Nadeln der Bäume verschwinden dann.
- Gras und Bodenpflanzen des Originals fehlen immer.
- **Keine Bots und kein Netzwerkspiel.** Allein kann man die Karten nur ansehen.
- In Gold Rush bleiben mit vier Spielern nur rund 0,1 MB frei. Kein Spiel wurde
  über die volle Zeit gespielt.
- Erfahrungspunkte und Einstellungen werden nicht auf der Memory Card gespeichert.
- Der Ton ist nicht angehört. Im Emulator kommt er an, und die Klänge des Menüs stimmen in der Aufnahme mit den
  Dateien überein. Bis Version 1.91 war das Spiel stumm.
- Den Controller hatte noch niemand in der Hand: Die Tasten sind im Emulator per
  Skript gedrückt worden.

## Bauen

Am einfachsten mit dem [Image Creator](../tools/gdicreator/README.md):

```sh
python tools/gdicreator/gdicreator.py --et ZIEL --gdi          # lädt das Spiel
python tools/gdicreator/gdicreator.py ORDNER --et ZIEL --gdi   # nimmt deinen Ordner
```

Selbst übersetzen, mit KallistiOS, Python 3, numpy und Pillow:

```sh
source $KOS_BASE/environ.sh
make -C et dc -j4        # Programm
make -C et creator       # dasselbe, dazu die Dateien für den Creator
make -C et host          # 32-Bit-Fassung für Linux zum Testen, braucht g++-multilib
python3 -I et/tools/convert.py ORDNER/etmain daten/etmain/pak0.pk3
```

## Steuerung

Jeder Spieler hat einen Controller.

| Taste | im Spiel | mit gehaltenem L |
|---|---|---|
| Stick | umsehen | umsehen |
| Steuerkreuz hoch | vorwärts | sprinten |
| Steuerkreuz runter | rückwärts | Punktetafel |
| Steuerkreuz links/rechts | seitwärts | zur Seite lehnen |
| R | schießen | zweite Funktion der Waffe |
| L kurz drücken | nächste Waffe | |
| A | benutzen | Ausrüstung der Klasse |
| B | nachladen | vorige Waffe |
| X | springen | Fernglas oder Zielfernrohr |
| Y | ducken | hinlegen |
| Start | Menü; auf einem freien Controller: beitreten | |

Im Menü wählt das Steuerkreuz oder der Stick, A bestätigt, B geht zurück. START beginnt im Hauptmenü das
Level und schließt im Spiel das Menü. Die Belegung steht auch im Spiel: „Controls ...“ im Hauptmenü und unter
START, „Settings, controls, end“. Die Tabelle am Ende einer Runde verlässt jeder mit A.

Die Controller können in beliebigen Anschlüssen stecken. Wer das Level startet, ist Spieler 1. Nach dem
Umstecken drückt man START. Einstellungen gelten für alle Spieler und nur bis zum Ausschalten.

## Entwicklung

Der erste Spieler ist wie im Original mit dem eingebauten Server verbunden. Die
anderen sind dort Teilnehmer ohne Verbindung (`engine/et/server/sv_split.c`);
ihre Eingaben kommen aus `engine/et/client/cl_split.c`. Der Teil des Spiels, der
zeichnet, hat dafür vier Ansichten (`cgViews` in `engine/et/cgame/`).

| | |
|---|---|
| `sys/` | Grafik (`et_pvr.c`), Ton, Controller, Speicher, Menü; `et_soft.c` zeichnet auf dem PC |
| `compat/` | Ersatz für Teile der Systembibliotheken |
| `tools/` | Konverter: Karten, Modelle, Texturen, Klänge |

Startbefehle wie `+set et_players 4 +devmap goldrush` gehen auf dem PC und bei
selbst gebauten Discs.

Die Dateien liegen auf der Disc in der Reihenfolge, in der das Spiel sie liest (`tools/etdata/order.py`, aus
Protokollen mit `+set fs_debug 1`), und werden ohne Umweg über das Verzeichnis des Archivs geöffnet: Jeder Sprung
kostet ein echtes Laufwerk mehr Zeit als das Lesen.
