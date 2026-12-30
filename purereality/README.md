# PureReality

Eine eigene Laufzeit für die Dreamcast, die Inhalte und Blueprint-Bytecode von Spielen mit der Unreal Engine 4
ausführen soll, dazu ein Konverter für den PC. Sie ist allgemein gehalten und nicht für ein bestimmtes Spiel gemacht.
PureReality ist ein unabhängiges Projekt ohne Verbindung zu Epic Games und enthält keinen Code der Unreal Engine.

**Stand: Es gibt nur das Analysewerkzeug (Schritt 1). Auf der Dreamcast läuft noch nichts.**

- Du brauchst deine eigenen Spieldateien. Hier liegen keine, und keine werden geladen.
- Verschlüsselte Pakete werden gemeldet, nicht geöffnet.
- Was ein Spiel in C++ macht, steckt in seinem Programm und nicht in den Daten. Dieser Teil fehlt der Laufzeit.

| Schritt | Inhalt | Stand |
|---|---|---|
| 1 | Pakete lesen, Inhalt und Anteil der Logik zeigen | fertig, Grenzen siehe unten |
| 2 | Interpreter für den Bytecode | offen |
| 3 | Konverter für Modelle, Texturen, Animationen, Töne | offen |
| 4 | Laufzeit auf der Dreamcast, Einbau in den Creator | offen |

## Analyse

Braucht nur Python ab 3.10. Verändert und entpackt nichts.

    python purereality/scan/ue4scan.py ORDNER_DES_SPIELS --json bericht.json

Die Ausgabe zeigt:

- **Contents:** Arten von Inhalten mit Anzahl und Größe
- **Logic as bytecode:** Blueprint-Klassen, Funktionen und Menge des Codes, den ein Interpreter ausführen könnte
- **Logic in C++:** Klassen und Funktionen des Spiels, die die Daten aufrufen, die aber nur im Programm stehen. Sind es viele,
  eignet sich das Spiel schlecht. Wie viel C++ insgesamt im Programm steckt, zeigen die Daten nicht
- **Not read:** was nicht gelesen wurde und warum

### Grenzen

- Liest `.pak` Version 1 bis 11 mit Zlib oder Gzip und lose `.uasset`/`.umap`. Oodle, IoStore (`.utoc`/`.ucas`) und die
  Unreal Engine 5 gehen nicht
- Geprüft an 59 einzelnen echten Paketen und an einem ganzen gepackten Spiel (`.pak` der Unreal Engine 4.12:
  [UE4-SteamVR-Fundamentals](https://github.com/1runeberg/UE4-SteamVR-Fundamentals), MIT). Neuere `.pak` bisher nur an selbst erzeugten

Tests: `python -m pytest purereality/scan/tests`
