# Aliens versus Predator für die Dreamcast

Die beiden kostenlosen PC-Demos von **Aliens versus Predator** (Rebellion, 1999) auf einer Disc: die **Marine Demo**
(Version 1.4 vom November 1998) und die **Alien Demo** (Version 1.2 vom Januar 1999). Grundlage ist der von Rebellion
veröffentlichte Quelltext in der portablen Fassung von icculus.org und NakedAVP (`engine/avp`). Grafik, Ton, Steuerung,
Speichern und das Lesen der Disc sind für die Dreamcast neu geschrieben (`avp/sys`).

Spiel von **Rebellion**. Der Quelltext darf **nicht kommerziell** genutzt werden, also darf auch keine Disc verkauft werden.
Den genauen Text enthält [LICENSE](LICENSE). Daten der Demos sind nicht in diesem Repository.

## Disc erstellen

Am einfachsten mit dem [Disc Creator](../tools/gdicreator/README.md#aliens-versus-predator-1): Er lädt beide Demos, prüft
sie, wandelt sie um und schreibt GDI oder CDI. Es geht auch mit einem Ordner, in dem eine Demo oder beide liegen, ausgepackt
oder als `.zip`:

```sh
python tools/gdicreator/gdicreator.py --avp ZIEL --gdi              # lädt die Demos (121 MB)
python tools/gdicreator/gdicreator.py --avp ZIEL ORDNER --cdi
```

## Steuerung

| | Marine | Alien |
|---|---|---|
| Analogstick | umsehen, drehen | umsehen, drehen |
| Steuerkreuz | gehen, seitwärts gehen | gehen, seitwärts gehen |
| R | feuern | Klauen |
| L | kurz: nächste Waffe | Schwanz |
| A | springen | springen |
| B | Leuchtfackel | Sicht wechseln |
| X | benutzen | benutzen |
| Y | ducken | ducken, gehalten: an Wänden und Decken laufen |
| START | Menü | Menü |

Beim Marine mit gehaltenem L: R zweiter Feuermodus, B Restlichtverstärker, X vorige Waffe, Y letzte Nachricht.

Im Menü unter „Controls“ lassen sich Empfindlichkeit und Richtung einstellen, unter „Picture and Sound“ Helligkeit und
Lautstärke. Einstellungen, Schwierigkeitsgrad und Bestleistungen kommen auf die Memory Card, für jede Demo eine Datei mit
14 Blöcken.

## Stand

- Beide Level von Anfang bis Ende mit Statistik, Neustart, drei Schwierigkeitsgraden und Wechsel zwischen den Demos.
- Getestet **nur in Flycast** mit den 16 MB der Konsole, nicht auf einer echten Dreamcast. In Kämpfen beim Marine im
  Mittel rund 50, beim Alien rund 30 Bilder je Sekunde, mit vielen Gegnern auf einmal kurz 10 bis 15. Laden etwa 5 Sekunden (im Emulator).
- Frei bleiben beim Marine rund 4,8 MB, beim Alien rund 1 MB.
- Es fehlen: Filme und Musik der Demos, Mehrspieler, Sprachen außer Englisch. Mit der Vollversion geht es nicht.

## Bauen und testen

```sh
source ~/kallistios/environ.sh
make -C avp dc            # Programme für die Dreamcast, nach build/avp
make -C avp host          # dasselbe ohne Bild für den PC, für Tests
make -C avp creator       # Programme für den Disc Creator
python3 avp/tools/convert.py DEMO ZIEL/marine
scripts/test-avp.sh ZIEL NAME "100-102:A =300 !400" 60
cd tools/gdicreator && python3 -m pytest tests/test_avp.py
```

Für Videos spielt mit `make -C avp dc OUT=../build/avpf EXTRA=-DA_FILM` ein Autopilot (`sys/a_film.c`). Die Orte stehen in
`PLAN="ms:Raum,Eingang ..."` für `make-disc.sh`; in den normalen Programmen ist davon nichts enthalten.

| Ordner | Inhalt |
|---|---|
| `sys/` | Dreamcast: Start, Bild (PowerVR2), Ton (AICA), Dateien, Memory Card, eigene Texte |
| `tools/avpdata/` | Umwandler für Bilder, Modelle, Klänge und Texte der Demos |
| `../engine/avp/` | Quelltext des Spiels |
