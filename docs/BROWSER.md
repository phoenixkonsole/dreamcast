# Browser für die Dreamcast

Stand: NetSurf läuft in Flycast, zeigt Seiten von der Disc an und lässt sich mit
Joypad, Maus und Tastatur bedienen. YouTube-Suche und Player laufen dort mit
gespeicherten Antworten und einem Testfilm. Netzwerk und echte Hardware sind noch
nicht getestet.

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

### Was nur die echte Konsole nicht verzeiht

- **Ausrichtung:** Die SH-4 hält bei einer Vier-Byte-Zahl an einer nicht durch vier teilbaren
  Adresse an, Flycast macht weiter. `browser/align.sh` baut den Browser mit allen Bibliotheken
  so, dass er solche Stellen mit `[ALIGN]` meldet (`-fsanitize=alignment`). Die eine Zeile zu
  `align_dc.c` ist der Selbsttest; fehlt sie, hat die Prüfung nicht gearbeitet.
  Nicht geprüft werden so KallistiOS (samt Netzwerk), newlib, libgcc und Assembler. Was der JIT erzeugt,
  prüft `browser/tests/js.sh pc`: qemu-sh4 bricht dort bei einem falschen Zugriff ab.
- **`uint32_t` ist `long`:** Viel fremder Code greift über `int *` darauf zu. Ohne
  `-fno-strict-aliasing` darf der Compiler solche Zugriffe übergehen; `for (c of "abc")` lief
  dadurch bis 1.8 endlos. Auf dem PC fällt das nicht auf.

## Vorgaben

- Läuft vollständig auf der Dreamcast, ohne Hilfsrechner. Deshalb kein WebKit.
- Eigene Oberfläche, bedienbar mit Joypad, Tastatur und Maus.
- YouTube: suchen und abspielen.
- Der Image Creator (`tools/gdicreator`) baut auch Browser-Images.

## Aufbau

| Teil | Grundlage |
|---|---|
| HTML, CSS, Layout | NetSurf 3.11 (GPLv2) |
| JavaScript | QuickJS 2025-09-13 (MIT) mit eigenem JIT für den SH-4 |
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
| Joypad | Steuerkreuz tippen: nächster Link oder nächstes Feld, halten: rollen, Stick: Zeiger, A: klicken, B: zurück, X: tippen, Y: neu laden oder anhalten, L/R: einen Bildschirm hoch/runter, START: Menü |
| Maus | links: klicken, rechts: Menü, Rad: rollen |
| Tastatur | deutsch oder US (Menü), F1/Esc: Menü, F5: neu laden, F6 oder Strg+L: Adresse, Alt+Links/Rechts: zurück/vor, Strg und + - 0: Zoom, Strg+B: Lesezeichen, Strg+D: Seite merken oder vergessen |

- Alle vier Anschlüsse zählen gleich, auch für Y beim Start.
- Das Steuerkreuz (`browser/dc/jump_dc.c`) sucht in den Boxen der Seite den nächsten
  Link, Knopf oder das nächste Feld und umrahmt es. Ist keins zu sehen, rollt die Seite.
  In einer offenen Auswahlliste geht es von Zeile zu Zeile. Auf der Wikipedia-Seite
  dauert ein Sprung 10 ms (Flycast).
- Im Menü: „Tastenbelegung“ zeigt diese Tabelle, „Zeigertempo“ hat fünf Stufen (wird
  auf der Memory Card gemerkt).
- Ohne angeschlossene Tastatur öffnet ein Klick in ein Textfeld die
  Bildschirmtastatur. Die Seite rückt so weit hoch, dass das Feld sichtbar bleibt.
- Adresse: Eingaben mit Leerzeichen oder ohne Punkt gehen an die Suche.
- „TV-Rand“ zeigt die Seite in 92,5 % der Größe, für Fernseher, die den Rand
  abschneiden.
- Rollen auf dem Wikipedia-Artikel: 7,7 ms je Schritt (Flycast).
- Zoom: Tasten „Größer“ und „Kleiner“ im Menü, siehe „Schrift und Zoom“.

## Sprache und Einstellungen

Der Browser startet auf Englisch. Deutsch, Tastaturbelegung und TV-Rand stellt man
im Menü um; beim Schließen landet die Wahl auf der ersten Memory Card (Datei
`DCBROWSER`). Beide Sprachen sind auf jeder Disc.

## Lesezeichen und Cookies

`browser/dc/store_dc.c` legt beides gepackt (zlib) auf die erste Memory Card.

- Lesezeichen: höchstens 50, Datei `DCBOOKMARKS`. Liste im Menü oder mit Strg+B,
  A öffnet, zweimal X (oder das Kreuz) löscht. Gespeichert wird sofort.
- Cookies: Datei `DCCOOKIES`, höchstens 12 KB; die am längsten unbenutzten fallen
  zuerst weg. Gespeichert wird 2 s nach dem Laden einer Seite, wenn sich etwas Wesentliches
  geändert hat, und höchstens alle 20 s. Speicher der Karte nutzt sich beim Schreiben ab.
- Cookies ohne Ablaufdatum gelten wie in jedem Browser nur bis zum Ausschalten.
  Anmeldungen bleiben also nur, wenn die Seite das vorsieht („Angemeldet bleiben“).
- Alles liegt unverschlüsselt auf der Karte. „Alle Cookies löschen“ steht auf der
  Startseite; der Verweis wirkt nur von Seiten des Browsers aus.
- Tests: Die Datei `res/cookies` auf einer Testdisc (`EXTRA`) ersetzt die der Karte.
  Mit einer echten Anmeldung im Netz ist das noch nicht geprüft.

## Werbeblocker

Was gesperrt ist, wird gar nicht erst geladen: das spart Netz, Speicher und Rechenzeit.
Schalter im Menü, dort steht auch, wie viel auf der Seite gesperrt wurde.

- Grundlage: EasyList und EasyPrivacy, gekürzt auf Domains unter den 300.000 verbreitetsten Seiten
  (`browser/ads/adblock.py`): 25.332 Domains und 4.143 Adressanfänge, 118 KB im RAM.
- Gesperrt werden Skripte, Bilder, Stylesheets und Rahmen, nie die geöffnete Seite selbst. Für ein
  gesperrtes Bild oder einen Rahmen bleibt kein Platz frei; `adblock.css` blendet übliche Werbekästen aus.
- Regeln mit Platzhaltern und die 13.600 Ausblend-Regeln der EasyList fehlen, sie kosten zu viel Speicher.
- Liste erneuern: die Dateien herunterladen (Adressen in `adblock.py`), dann `browser/ads/adblock.py
  easylist.txt easyprivacy.txt top-1m.csv`. Test am PC: `browser/tests/ads.sh`.

## YouTube

Im Menü, auf der Startseite oder über einen Link auf ein Video. Die Ansicht
(`browser/dc/yt_dc.c`) läuft im Thread von NetSurf. Die Webseite steht solange still,
die Rechenzeit gehört dem Film.

| | Liste | Film |
|---|---|---|
| Joypad | A: abspielen, X/START: suchen, L/R: blättern, B: Browser | A: Pause, links/rechts: 10 s, L/R: 1 min, B: zurück |
| Tastatur | tippen: suchen, Pfeile, Enter, Esc | Leertaste, Pfeile, Bild auf/ab, Esc |
| Maus | Kachel oder Suchfeld anklicken | Klick: Pause, Klick auf den Balken: springen |

- Suche und Vorschaubilder kommen direkt von YouTube, die Antwort wird beim Laden
  zerlegt und nicht aufgehoben (888 KB).
- Film: 144p H.264 und AAC, in Stücken von etwa fünf Sekunden (`yt_net.c`), Decoder
  aus FFmpeg 7.1.1 (`browser/ffmpeg.sh`, nur 8 Bit und einfache Genauigkeit).
- Ist die Konsole zu langsam, fällt erst das Glätten der Blockkanten weg, dann Bilder,
  auf denen kein anderes aufbaut.
- Gemessen in Flycast, Testfilm aus dem Speicher: 30 Bilder/s, 11 ms je Bild, höchstens
  8 ms Versatz. Flycast kennt keine Cache-Fehlzugriffe, die Konsole ist langsamer.
- Mit dem Wikipedia-Artikel im Hintergrund belegt der Heap 11,0 MB, etwa 0,5 MB
  bleiben. Reicht der Speicher nicht, kommt eine Meldung.
- Die Schnittstelle von YouTube ist nicht offiziell. Verweigert YouTube ein Video, steht
  der Grund auf dem Schirm; der Browser umgeht das nicht. Livestreams gehen nicht.
- **Noch nicht geprüft: ein Film über das Netzwerk.** Aus der Cloud verlangt YouTube
  eine Anmeldung. Suche und Bilder sind mit demselben Code am PC getestet.

Test: `browser/tests/youtube.sh SEARCH.json [WÖRTER]`, danach
`EXTRA=build/browser/yt scripts/test-browser.sh` (Antworten und Film von der Disc).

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

## JavaScript und HTML5

Im Menü abschaltbar, die Einstellung bleibt auf der Memory Card. Ohne JavaScript
zeigt der Browser den Inhalt von `<noscript>`.

- **JIT** (`browser/js/jit_sh4.c`): oft benutzte Funktionen werden in SH-4-Code
  übersetzt, der Rest läuft im Interpreter von QuickJS.
- **Speicher:** höchstens 4 MB für eine Seite. Leer braucht JavaScript 0,5 MB, mit
  Vue 1 MB. Der Start kostet 0,2 s je Seite (Flycast).
- **Geprüft in Flycast:** eigene Testseite für das DOM, jQuery, Vue und React.
- **Canvas 2D** (`canvas.c`, `ns_canvas.c`): Flächen, Pfade, Verläufe, Muster, Bilder,
  Text, `getImageData`. Die inneren Schleifen sind SH-4-Assembler. Über 640 × 480
  Pixel rechnet der Browser mit halber Auflösung.
- **`<video>`:** MP4 mit H.264 und AAC. Der Film läuft nach einem Klick im Vollbild,
  nicht in der Seite. Kein WebM, kein HLS.
- **`<audio>`, `new Audio()`:** MP3, AAC in MP4 und WAV. Aus Skripten läuft der Ton
  neben der Seite, bis zu acht zugleich, und erst nach einem Klick oder Tastendruck.
  Die Datei liegt dabei ganz im RAM. Ein MP3 kostet in Flycast rund 10 % Rechenzeit.
- **Fehlt:** WebGL, WebAudio, WebAssembly, Web Worker, `<script type=module>`.
- **`var()` und `calc()`** in allen CSS-Eigenschaften, dazu `min()`, `max()`, `clamp()` und `env()`. Rechnungen löst
  schon der Parser auf (`libcss/src/parse/calc.c`), nur Mischungen wie `100% - 20px` rechnet das Layout aus. Eigene
  Eigenschaften (`--name`) werden vererbt (`parse/var.c`); gleiche Sätze teilen sich alle Elemente, und eine Angabe
  mit eingesetzten Werten wird nur einmal gelesen. 750 Elemente neu aufbauen (Flycast): 273 ms mit festen Werten, 318 ms mit
  Variablen, 321 ms mit 48 weiteren Variablen je Element wie bei Tailwind. JavaScript liest sie mit
  `getPropertyValue('--name')`. Farben gehen auch als `rgb(0 0 0 / 15%)`; durchsichtige Farben werden mit der
  Hintergrundfarbe gemischt (nicht mit einem Bild darunter).
- **CSS Grid und Flex:** `display: grid` mit `fr`, `minmax()`, `repeat()`, `auto-fill`/`auto-fit`, Bereichen, benannten
  Linien und automatischem Platzieren (`layout_grid.c`; in Größen von Spalten und Zeilen geht auch `calc()`).
  Bei Flex sind `gap`, `justify-content`, `align-content`, `order`, `flex: 0 0 50%`, wachsende Kästen in Spalten und
  automatische Ränder dazugekommen. Ein Kasten wird nur dann ein zweites Mal gesetzt, wenn etwas darin von der
  neuen Höhe abhängt. Geprüft mit zufällig erzeugten Layouts gegen Chrome; Abweichungen gibt es noch in seltenen
  Fällen. Es fehlen `subgrid` und Linien vor dem Raster.

| Canvas, Flycast | Zeit |
|---|---:|
| Fläche 300 × 200 | 1,0 ms |
| Fläche 300 × 200, durchsichtig | 10,2 ms |
| Kreis, Radius 10 | 0,3 ms |
| Bild 64 × 48 | 0,2 ms |
| Kurzer Text | 0,2 ms |

Prüfungen: `browser/tests/js.sh`, `jsfuzz.py` (JIT gegen Interpreter), `canvas.c`,
`media.sh`.

## Hinweise

- Zertifikate: 117 Stellen von Mozilla (certifi) in `/cd/res/ca.pem`. curl liest
  sie für jede Verbindung neu, in Flycast 0,26 s und 250 KB Heap, ohne das Lesen
  von der Disc. YouTube nimmt
  zuerst nur die 9 Stellen in `ca-google.pem`, das spart je Verbindung etwa 230 KB.
  mbedTLS prüft keine Ablaufdaten, weil die Uhr der Konsole oft
  nicht stimmt.
- `stat()` meldet für Dateien, die nach `/ram` geschrieben wurden, die Größe des
  Puffers. Eigene Seiten deshalb mit `fs_ramdisk_attach` einhängen.

- NetSurf braucht mehr als die 64 KB Stack des Hauptthreads und läuft deshalb
  in einem eigenen Thread mit 256 KB.
- Ausgaben zweier Threads gleichzeitig führten zum Absturz.
- TLS: Die Konsole hat keine echte Zufallsquelle. `mbedtls_hardware_poll`
  mischt Speicherinhalt und Schwankungen der Zugriffszeiten. Für Bankgeschäfte
  und Ähnliches ist der Browser nicht gedacht.

## Schrift und Zoom

- `browser/ui/page_font.py` malt Liberation Sans und Mono (Maße wie Arial und
  Courier) einmal auf dem PC, geglättet und in 14 Größen: `page.bin`, 2 MB. Auf
  der Konsole läuft dafür keine Schriftbibliothek.
- `browser/dc/font_dc.c` lädt eine Größe erst, wenn eine Seite sie braucht (höchstens
  64 KB, in den Videospeicher). Höchstens 24 bleiben geladen.
- Latein, Griechisch und Kyrillisch sind enthalten. Was fehlt, zeigt die alte
  Pixelschrift von NetSurf, etwa Japanisch als Kästchen mit der Nummer.
- Zoom 80, 100, 125, 150 und 200 %: Der Browser ändert die Auflösung (dpi) und
  ordnet die Seite neu an, der Text bricht also um. Die Stufe liegt auf der Memory Card.
- Scrollen im Wikipedia-Artikel „Dreamcast“ in Flycast: 6,1 ms je Schritt, mit der
  Pixelschrift 6,4 ms. Der Videospeicher ist auf der Konsole beim Lesen langsamer
  als in Flycast, das ist dort noch zu messen.
- Dateien von der Disc mit `setvbuf(f, NULL, _IONBF, 0)` und in großen Stücken lesen:
  Mit dem Puffer der C-Bibliothek dauerte `ui.bin` 4,4 s statt 0,05 s.

## Prüfung des Anschlusses für YouTube

- Die Suche antwortet ohne Schlüssel und ohne JavaScript (geprüft, 21 Treffer).
- Die Adressen der Videos ließen sich aus der Cloud nicht abrufen: „Sign in to
  confirm you're not a bot“. Von einem privaten Anschluss ist das noch zu prüfen.
- Die Schnittstelle ist nicht offiziell. YouTube kann sie jederzeit ändern.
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
- [x] Englisch und Deutsch, Einstellungen auf der Memory Card
- [x] YouTube: Suche und Player
- [ ] Film von YouTube auf der Konsole prüfen
- [x] Geglättete Schrift in Seiten, Zoom
- [x] Lesezeichen und Cookies auf der Memory Card
- [ ] Anmeldung auf einer echten Seite prüfen
- [x] Werbeblocker
- [x] JavaScript mit JIT, Canvas 2D
- [x] `<video>` und `<audio>`
- [ ] Filme aus Webseiten über das Netz prüfen
- [x] CSS Grid, `gap` und `justify-content`
- [x] `calc()` und `var()` im CSS
- [x] Image Creator
