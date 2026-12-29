# Quake II und Kingpin für die Dreamcast

Zwei Spiele auf einer Grundlage, dem von id Software freigegebenen Quelltext von Quake II 3.19 (GPL v2 oder neuer):

- **Quake II**: die drei Level der freien Demo.
- **Kingpin: Life of Crime**: ein eigenes Programm, das die Level, Figuren, Bilder und Töne der PC-Demo
  liest und das Spiel nachbildet. Es enthält keinen Code von Xatrix oder Interplay; die Regeln (Gespräche,
  Anheuern, Läden, Waffen, Gegner) sind für dieses Projekt neu geschrieben und liegen in `quake2/kp/`.
  **Nur für Erwachsene:** Kingpin zeigt brutale Gewalt und hat eine sehr derbe Sprache.

Der Code von id Software liegt in `engine/quake2/`, alles für die Dreamcast hier.

**Hier sind keine Spieldaten enthalten.** Umgewandelte Daten und fertige Abbilder gehören weiter den
Herstellern: nicht weitergeben und nicht einchecken.

## Stand

Beide laufen mit den **16 MB einer unveränderten Dreamcast**, geprüft im Emulator Flycast.

- Quake II: alle drei Level starten, der Wechsel von einem zum nächsten geht, Speichern und Laden auch.
- Kingpin: alle sieben Karten der Demo (Vorspann, Straßen, Kanal, Bar, Pfandleihe, Motorradfahrt am Ende).
  Vom Vorspann bis zum Schlussbild geht alles: mit Leuten reden, Leute anheuern und mitnehmen, einkaufen,
  Schlüssel, Kämpfe mit Rohr, Pistole und Schrotflinte, Taschenlampe, Speichern und Laden.
- **Bis zu vier Spieler an einer Konsole** mit geteiltem Bildschirm: gegeneinander oder zusammen durch die Demo.
- **Spiel über das Netz** im Menü „Multiplayer“ (Kingpin: „Gang Bang“): eines eröffnen, im eigenen Netz suchen oder
  eine Adresse eingeben. Im Internet zeigt ein Treffpunkt die offenen Spiele und hilft Spielern hinter Routern. Mehrere Spieler an einer Konsole können ein Spiel eröffnen, dem andere über das Netz beitreten.
- **Dreamcast und PC zusammen:** Quake II spricht das Protokoll des Originals (34) und spielt mit anderen Programmen für Quake II in den
  Leveln der Demo. Für beide Spiele gibt es hier auch ein Programm für Windows und Linux; der Disc Creator legt es mit den Daten in den
  Ordner `Quake2_PC` oder `Kingpin_PC`. Das originale Kingpin kann nicht mitspielen. Server und Treffpunkt: [online/README.md](online/README.md).
- **Musik**: In keiner der beiden Demos ist welche. Deshalb gibt es je drei neue Stücke, die der Umwandler berechnet
  (`tools/q2data/music.py`), nicht die Musik der Originale. Die Lautstärke steht im Menü „Options“.
- Meist 60 Bilder je Sekunde in Flycast. Zu viert gemessen: Quake II 27, Kingpin 22 bis 27.

Noch offen:

- **Auf echter Hardware nicht ausprobiert.** Flycast rechnet nicht taktgenau, die Konsole kann langsamer sein.
- Mit nachgeahmtem Laufwerk (150 ms je Sprung, 1 MB/s, geschätzt) lädt ein Level von Quake II etwa 7,
  eines von Kingpin 11 bis 15 Sekunden.
- Der Ton ist nur gemessen, nicht angehört.
- Netz, ausprobiert mit Flycast und Broadband-Adapter: Eine Konsole findet Spiele über einen Treffpunkt und spielt mit PCs, beide
  Spiele; bei Quake II auch als Gastgeber und auf einem unveränderten Server von Yamagi Quake II. Zwei PCs hinter je einem Router finden
  sich ebenfalls, alles in einem nachgebauten Netz auf einem Rechner.
  **Nicht ausprobiert** sind LAN-Adapter, Modem, zwei Konsolen, die alten öffentlichen Serverlisten und das wirkliche Internet.
- Einen öffentlichen Treffpunkt gibt es noch nicht, siehe [online/README.md](online/README.md).
- Die Windows-Programme sind nur unter Wine gelaufen, nicht auf einem echten Windows. Für macOS gibt es keines.
- Ein Mensch hat noch keines der beiden durchgespielt, die Tasten sind per Skript gedrückt worden.
- Kingpin ist eine Nachbildung: Verhalten und Schaden der Gegner sind nach Gefühl eingestellt, nicht wie im Original.
  Der Regen ist nicht nachgebildet. Welcher Boden wie klingt, ist aus den Texturen erschlossen.
- Die Vollversionen gehen nicht.

## Steuerung

Im Spiel steht die Belegung unter „Options“, „controls ...“. Im Menü zählen alle angeschlossenen Controller, ein gehaltenes Steuerkreuz läuft weiter,
und A schaltet eine Auswahl um. Beim Verbinden mit einem Server führt B zurück ins Menü.

Der Stick sieht sich um. L gedrückt halten gibt den Tasten eine zweite Aufgabe, L kurz drücken nimmt die nächste Waffe.

### Quake II

| Taste | im Spiel | mit gehaltenem L | im Menü |
|---|---|---|---|
| Steuerkreuz | laufen, seitwärts | links/rechts: Gegenstand wählen | wählen |
| R | schießen | schießen | öffnen |
| A | Gegenstand benutzen | Gegenstand benutzen | öffnen |
| B | nächster Gegenstand | vorige Waffe | zurück |
| X | springen | Liste der Gegenstände | |
| Y | ducken | Auftrag | |
| Start | Menü | Menü | zurück |

### Kingpin

| Taste | im Spiel | mit gehaltenem L | im Menü |
|---|---|---|---|
| Steuerkreuz hoch | vorwärts | Angeheuerte angreifen lassen | wählen |
| Steuerkreuz runter | rückwärts | zeigen, was man hat | wählen |
| Steuerkreuz links | seitwärts | vorige Waffe | |
| Steuerkreuz rechts | seitwärts | Taschenlampe | |
| R | schießen, schlagen | schießen, schlagen | öffnen |
| A | benutzen, Tür öffnen | freundlich reden, zustimmen | öffnen |
| B | nachladen | unfreundlich reden, ablehnen | zurück |
| X | springen | Angeheuerte: mitkommen oder warten | |
| Y | ducken | Waffe wegstecken | |
| Start | Menü, Vorspann überspringen | Menü | zurück |

Mit gezogener Waffe redet kaum jemand. Im Laden wählt man mit hoch und runter, A kauft, X oder Y geht hinaus.
Die Belegung steht in `quake2/sys/q_pad.c`.

## Spielstände

Ein Stand wächst mit den besuchten Leveln: etwa 21 bis 80 Blöcke, wenn man
überall war. Er ist mit XZ gepackt. **Erst ausschalten, wenn oben „Saved on memory card“ steht.** Bei jedem neuen Level speichert das
Spiel von allein.

## Bauen

Gebraucht werden KallistiOS, `genisoimage`, Python 3 mit numpy und Pillow und der Ordner der Demo
(`Install/Data/baseq2` oder `main`). Die Installationsprogramme lassen sich mit einem Programm für ZIP-Archive öffnen.

```sh
source $KOS_BASE/environ.sh
make -C quake2 dc -j4                                               # beide Programme
python3 -I quake2/tools/convert.py ORDNER/baseq2 daten/data.q2d     # Daten umwandeln
quake2/tools/make-disc.sh daten/data.q2d abbild                     # Quake II
ELF=build/quake2/dc/kingpin.elf quake2/tools/make-disc.sh daten/data.q2d abbild     # Kingpin
make -C quake2 creator                                              # Programme für den Image Creator
```

Programme für PCs: `make -C quake2 pc` (Linux, mit SDL 2) und `make -C quake2 win SDL=ORDNER` (mingw-w64; im Ordner liegen `include`,
`libSDL2.a` und `SDL2.dll`). `make -C quake2 creator-pc SDL=ORDNER` packt beide für den Creator. Tasten: `quake2/pc/*.txt`.

`make -C quake2 host` baut beide für den PC (32 Bit) mit einem eigenen Bild ohne Fenster, für Tests: `RT_STEPS` drückt
Tasten und gibt Befehle ein, `RT_SHOT` und `RT_SHOTDIR` legen Bilder ab, `RT_SAVES` ist die Memory Card, `RT_SOUND`
schreibt den Ton. `DISC=1` macht das Lesen in einem Emulator so langsam wie auf einem Laufwerk.

`make -C quake2 dc ALIGN=1 OUT=../build/q2align` meldet Zugriffe auf krumme Adressen (`[ALIGN]` im Protokoll), an denen eine echte Konsole
anhält und Flycast nicht. Es braucht `Dreamcast.RamMod32MB=yes`; die eine Zeile zu `q_align.c` ist der Beweis, dass die Prüfung arbeitet.
Am 29.12.2026 gab es keine Funde: alle Karten beider Spiele, Speichern, Laden, vier Spieler und Netz über den Broadband-Adapter.
Modem, LAN-Adapter und der Code von KallistiOS selbst sind damit nicht geprüft.

## Aufbau

| Ordner | Inhalt |
|---|---|
| `quake2/sys` | Grafik (`r_*.c`), Ton (`s_main.c`, Musik `s_music.c`), geteilter Bildschirm (`q_split.c`, `q_view.c`), Netz (`q_net.c`, `q_multi.c`), Controller, Memory Card, Lesen von der Disc |
| `quake2/online` | Treffpunkt für Spiele im Internet, Anleitung für Server |
| `quake2/pc` | was zu den Programmen für PCs gehört; Fenster und Ton in `sys/q_win.c`, Bild in `sys/r_gl.c` |
| `quake2/kp` | Regeln und Anzeige von Kingpin |
| `quake2/tools` | Umwandlung der Daten; `make-order.py` legt fest, in welcher Reihenfolge sie auf der Disc liegen |
| `engine/quake2` | Quelltext von id Software mit den nötigen Änderungen |

Eigene Musik: `music/track02.wav` und so weiter in den Ordner der Demo legen, bevor man mit `convert.py` umwandelt; die Zahl
ist die CD-Spur, die ein Level verlangt.

Der größte Speicherblock, die Geometrie eines Levels, ist fest reserviert: Sonst zerstückeln viele Levelwechsel den Speicher.
