# Browser für die Dreamcast

Stand: Machbarkeit geprüft, noch kein lauffähiges Programm.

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

## YouTube

- Die Suche antwortet ohne Schlüssel und ohne JavaScript (geprüft, 21 Treffer).
- Die Adressen der Videos ließen sich aus der Cloud nicht abrufen: „Sign in to
  confirm you're not a bot“. Von einem privaten Anschluss ist das noch zu prüfen.
- Die Schnittstelle ist nicht offiziell. YouTube kann sie jederzeit ändern.
- 144p ist das Ziel, weil 360p für den SH-4 nach grober Rechnung zu viel ist.
  Die Geschwindigkeit des Decoders ist noch nicht gemessen.

## Nächste Schritte

- [ ] NetSurf und Bibliotheken für den SH-4 bauen, Seite in Flycast anzeigen
- [ ] H.264 in 144p auf dem SH-4 messen
- [ ] Oberfläche und Eingabe
- [ ] YouTube-Suche und Wiedergabe
- [ ] Image Creator
