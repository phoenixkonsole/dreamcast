# Wenn das Spiel auf der Konsole stehen bleibt

Statt ins Menü der Konsole zurückzufallen, zeigt das Spiel einen blauen
Bildschirm (`dc/sys/dc_crash.cpp`): was passiert ist, die Register und die
Rücksprungadressen auf dem Stapel. Ein Foto davon reicht für die Suche.

Bleibt nur das Bild stehen, zeigt **START + unten + X + Y** (eine Sekunde
gehalten, erster Controller) dieselbe Seite für die Stelle, an der die Engine
gerade ist.

| Zeile | Bedeutung |
|---|---|
| `code` | Prüfsumme des Programms: gehört das Foto zu dieser ELF-Datei? |
| `graphics` | Vertex-Speicher des Grafikchips: Stand, Anfang, Ende |
| `PC`, `PR` | Befehl und Rücksprung |
| `way` | was auf dem Stapel wie eine Adresse im Code aussieht, die letzte zuerst; manches davon ist alt |

Auswerten mit der ELF-Datei desselben Stands (derselbe Commit, `make -C dc`):

```
scripts/crash.py build/dc/doom3.elf 27bde601 8c29a506 8c29a580 8c2a5bb0
```

Zum Ausprobieren: `make -C dc CRASHTEST=15000` bleibt nach 15 s absichtlich
stehen. Flycast zeigt die Seite nur mit `rend.EmulateFramebuffer=yes`.

`make -C dc ALIGN=1` meldet auf der seriellen Schnittstelle jeden Zugriff auf
eine Adresse, die nicht passend ausgerichtet ist. Der Emulator lässt so etwas
durch, die Konsole hält an.
