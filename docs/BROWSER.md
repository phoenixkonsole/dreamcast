# Browser für die Dreamcast

Stand: NetSurf läuft in Flycast und zeigt Seiten von der Disc an. Netzwerk,
Eingabegeräte und echte Hardware sind noch nicht getestet, YouTube fehlt noch.

## Bauen und testen

```sh
scripts/setup-toolchain.sh
browser/build.sh                                  # → build/browser/netsurf.elf
source ~/kallistios/environ.sh
FLYCAST=scripts/flycast-flatpak.sh PICTURE=bild.png scripts/test-browser.sh file:///cd/res/welcome.html 25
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

## Hinweise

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
- 144p ist das Ziel, weil 360p für den SH-4 nach grober Rechnung zu viel ist.
  Die Geschwindigkeit des Decoders ist noch nicht gemessen.

## Nächste Schritte

- [x] NetSurf und Bibliotheken für den SH-4 bauen, Seite in Flycast anzeigen
- [ ] Netzwerk und HTTPS (Zertifikate) testen
- [ ] HTML nach dem Einlesen freigeben, Bilder nur bei Bedarf entpacken
- [ ] H.264 in 144p auf dem SH-4 messen
- [ ] Oberfläche und Eingabe
- [ ] YouTube-Suche und Wiedergabe
- [ ] Image Creator
