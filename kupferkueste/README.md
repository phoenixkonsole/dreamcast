# Kupferküste

Ein eigenständiges Arcade-Rennspiel für den Sega Dreamcast: eine offene Inselstadt
mit Hügeln und Rampen, Verkehr, Rivalen, Boost und Crashes, gezeichnet im Comic-Stil
(Cel-Shading). Stadt, Autos, Texturen, Geräusche und Musik erzeugt dieses Verzeichnis
selbst; es enthält und benötigt keine Daten anderer Spiele. Die Schrift ist DejaVu Sans.

## Bauen

    source $KOS_BASE/environ.sh      # KallistiOS, siehe ../scripts/setup-toolchain.sh
    make                             # braucht python3 mit numpy und Pillow
    make test                        # Simulation auf dem PC, ohne KallistiOS

Ergebnis in `build/kk/`: `kupferkueste.cdi` zum Brennen auf CD-R (bootet auf Konsolen,
die MIL-CDs starten) und `gdi/disc.gdi` für Emulatoren und Laufwerksersatz.

## Steuerung

| Taste | Funktion |
|---|---|
| Stick / Steuerkreuz | Lenken |
| R / L | Gas / Bremse, rückwärts |
| A | Boost, sobald die Leiste voll ist |
| B | Handbremse: driften |
| X | Blick zurück |
| Y | Rennen starten (in einer Leuchtsäule) |
| Start | Pause |

Die Leiste füllen: Gegenverkehr, knappes Überholen, Driften, Sprünge, Rammen, Kupferkisten.

Sprachen: Englisch (Standard), Deutsch, Französisch, umschaltbar im Titelmenü.
Texte: `src/lang.h`. Die Wahl gilt bis zum Ausschalten.

## Modi

- **Freie Fahrt**: 40 Kupferkisten suchen, sechs Leuchtsäulen starten Rennen.
- **Sprint**: gegen fünf Rivalen durch die Tore, jedes Tor gibt Zeit.
- **Jagd**: fünf Rivalen in zwei Minuten rammen.
- **Zeitfahren**: allein gegen die Uhr.

## Aufbau

| Datei | Inhalt |
|---|---|
| `src/city.c` | Stadtgenerator und Bodenhöhe |
| `src/game.c` | Fahren, Verkehr, Rivalen, Crashes, Regeln, Kamera |
| `src/render.c` | PowerVR2: Lichtrampe in drei Stufen, Konturen als umgestülpte Hüllen, Anzeigen |
| `src/main.c` | Start, Controller, Ton |
| `tools/make_assets.py` | Texturen, Geräusche, Musik |
| `tools/make_disc.py` | CDI und GDI |

Bestzeiten werden noch nicht auf der VMU gespeichert.
