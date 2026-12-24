# Browser für die Dreamcast

Stand: NetSurf läuft in Flycast, zeigt Seiten von der Disc an und lässt sich mit
Joypad, Maus und Tastatur bedienen. Netzwerk und echte Hardware sind noch nicht
getestet, YouTube fehlt noch.

## Bauen und testen

```sh
scripts/setup-toolchain.sh
browser/build.sh                                  # → build/browser/netsurf.elf
source ~/kallistios/environ.sh
FLYCAST=scripts/flycast-flatpak.sh PICTURE=bild.png scripts/test-browser.sh "" 25
browser/creator.sh                                # → tools/gdicreator/resources/browser
python tools/gdicreator/gdicreator.py --browser ZIEL       # GDI und CDI
```

`EXTRA=ordner` legt eigene Seiten auf die Test-Disc, `NET=yes` schaltet den
emulierten Netzwerkadapter ein.

## Vorgaben

- Läuft vollständig auf der Dreamcast, ohne Hilfsrechner. Deshalb kein WebKit.
- Eigene Oberfläche, bedienbar mit Joypad, Tastatur und Maus.
- YouTube: suchen und abspielen.
- Der Image Creator (`tools/gdicreator`) baut auch Browser-Images.

## Aufbau (geplant)

| Teil | Grundlage |
|---|---|
| HTML, CSS, Layout | NetSurf 3.11 (GPLv2), ohne JavaScript |
| Netz | KallistiOS, curl, mbedTLS |
| Anzeige | Seite im VRAM, Oberfläche und Rollen über PowerVR |
| YouTube | eigene Oberfläche, direkte Anfragen an die Suche |
| Video | H.264 in 144p und AAC in Software, Ton über AICA |

NetSurf steht unter GPLv2 (nur diese Version), die Engine in `engine/` unter
GPLv3. Der Browser bleibt deshalb ein eigenes Programm und verwendet keinen
Code aus `engine/` oder `dc/`.

## Speicher

NetSurf als 32-Bit-Build unter Linux, 640 × 480 mit 16 Bit, gemessen mit massif.
Code und Daten: 3,2 MB (x86, der SH-4-Wert steht noch aus).

| Seite (lokale Datei) | Heap am Ende | Spitze |
|---|---:|---:|
| `about:blank` | 1,3 MB | 2,6 MB |
| example.com | 1,4 MB | 2,7 MB |
| Wikipedia „Dreamcast“ (275 KB HTML) | 10,4 MB | 15,4 MB |

Der Lauf mit Wikipedia wurde nach 50 s beendet; ob die Seite da fertig war, ist
nicht geprüft. In den Werten stecken rund 2 MB OpenSSL, 1,3 MB für eine Miniatur
im Verlauf und 0,6 MB Bildspeicher. Auf der Dreamcast entfallen sie weitgehend
(mbedTLS, keine Miniaturen, Bild im VRAM).

### In Flycast (16 MB RAM)

Programm: 3,76 MB. Ohne Netz, also ohne die Bilder und externen Stylesheets der Seite.

| Seite | Heap | Größter Heap | Ladezeit laut NetSurf |
|---|---:|---:|---:|
| Willkommensseite mit Bild | 1,5 MB | 1,6 MB | 0,7 s |
| Wikipedia „Dreamcast“ (275 KB HTML) | 7,5 MB | 8,0 MB | 5,7 s |

Die Zeiten gelten für Flycast mit schnellem Laufwerk (`FastGDRomLoad`). Der
Heap wird alle fünf Sekunden gemessen, kurze Spitzen dazwischen fehlen.

HTML und CSS liegen nach dem Einlesen gepackt im RAM (zlib): 275 KB HTML werden
79 KB, der Heap sinkt bei Wikipedia auf 7,3 MB. „Zurück“ entpackt sie wieder. Die
Spitze während des Ladens ändert das nicht. Bilder bleiben als JPEG oder PNG im
RAM und werden erst zum Zeichnen entpackt, das macht NetSurf von sich aus.

## Oberfläche und Bedienung

Die Seite hat den ganzen Bildschirm. Menü, Bildschirmtastatur, Meldungen und
Zeiger zeichnet der PowerVR darüber (`browser/dc/ui_dc.c`), aus einer Textur mit
Schrift und Symbolen (`browser/ui/ui.bin`, erzeugt von `browser/ui/atlas.py`). Das
läuft in einem eigenen Thread, der auch die Geräte abfragt: Zeiger und Menü
bleiben flüssig, während NetSurf eine Seite aufbaut.

| Gerät | Belegung |
|---|---|
| Joypad | Stick: Zeiger, A: klicken, B: zurück, X: tippen, Y: neu laden oder anhalten, Steuerkreuz: rollen, L/R: Seite zurück/vor, START: Menü |
| Maus | links: klicken, rechts: Menü, Rad: rollen |
| Tastatur | deutsch oder US (Menü), F1/Esc: Menü, F5: neu laden, F6 oder Strg+L: Adresse, Alt+Links/Rechts: zurück/vor |

- Ohne angeschlossene Tastatur öffnet ein Klick in ein Textfeld die
  Bildschirmtastatur. Die Seite rückt so weit hoch, dass das Feld sichtbar bleibt.
- Adresse: Eingaben mit Leerzeichen oder ohne Punkt gehen an die Suche.
- „TV-Rand“ zeigt die Seite in 92,5 % der Größe, für Fernseher, die den Rand
  abschneiden.
- Rollen auf dem Wikipedia-Artikel: 7,7 ms je Schritt (Flycast).
- Zoom fehlt: Die eingebaute Schrift hat nur feste Größen, beim Verkleinern
  überlappen die Texte.

## Video

Decoder aus FFmpeg 7.1.1, 10 s „Big Buck Bunny“ als H.264 Main mit 30 Bildern/s,
gemessen in Flycast mit `browser/tests/bench_codec.sh`:

| Format | Bilder/s | Rechenzeit bei 30 Bildern/s | Langsamstes Bild |
|---|---:|---:|---:|
| 256 × 144, 100 kbit/s | 80 | 38 % | 50 ms |
| 256 × 144 ohne Deblocking | 99 | 30 % | 44 ms |
| 426 × 240, 240 kbit/s | 27 | 112 % | 138 ms |
| 426 × 240 ohne Deblocking | 35 | 86 % | 119 ms |
| AAC, 44,1 kHz Stereo | | 6 % | |

Flycast bildet Wartezeiten auf den Speicher kaum nach, die Konsole ist also
langsamer. 144p hat dafür Reserve, 240p nicht. Netzwerk, TLS und die Ausgabe
kommen noch dazu.

## Hinweise

- Zertifikate: 117 Stellen von Mozilla (certifi) in `/cd/res/ca.pem`. curl liest
  sie für jede Verbindung neu, in Flycast 0,26 s und 250 KB Heap, ohne das Lesen
  von der Disc. mbedTLS prüft keine Ablaufdaten, weil die Uhr der Konsole oft
  nicht stimmt.
- `stat()` meldet für Dateien, die nach `/ram` geschrieben wurden, die Größe des
  Puffers. Eigene Seiten deshalb mit `fs_ramdisk_attach` einhängen.

- NetSurf braucht mehr als die 64 KB Stack des Hauptthreads und läuft deshalb
  in einem eigenen Thread mit 256 KB.
- Ausgaben zweier Threads gleichzeitig führten zum Absturz.
- TLS: Die Konsole hat keine echte Zufallsquelle. `mbedtls_hardware_poll`
  mischt Speicherinhalt und Schwankungen der Zugriffszeiten. Für Bankgeschäfte
  und Ähnliches ist der Browser nicht gedacht.

## YouTube

- Die Suche antwortet ohne Schlüssel und ohne JavaScript (geprüft, 21 Treffer).
- Die Adressen der Videos ließen sich aus der Cloud nicht abrufen: „Sign in to
  confirm you're not a bot“. Von einem privaten Anschluss ist das noch zu prüfen.
- Die Schnittstelle ist nicht offiziell. YouTube kann sie jederzeit ändern.
- 144p ist das Ziel, siehe „Video“.
- Prüfung auf der Konsole: Y beim Start halten (`browser/dc/status_dc.c`). Auf dem
  PC: `browser/tests/status.sh`, mit `FAKE=yes` für den Fall, dass YouTube die
  Adressen herausgibt.

## Nächste Schritte

- [x] NetSurf und Bibliotheken für den SH-4 bauen, Seite in Flycast anzeigen
- [ ] Netzwerk und HTTPS (Zertifikate) testen
- [x] Quelltext nach dem Einlesen packen
- [ ] Spitze beim Laden großer Seiten senken
- [x] H.264 in 144p messen (Flycast)
- [x] Joypad, Maus und Tastatur
- [x] Eigene Oberfläche, Bildschirmtastatur, deutsche Tastatur
- [ ] Geglättete Schrift in Seiten, Zoom
- [ ] YouTube-Suche und Wiedergabe
- [x] Image Creator
