# PlayStation auf der Dreamcast

Ein Emulator, der Discs und Homebrew der ersten PlayStation auf der Dreamcast startet. Er braucht **kein BIOS von Sony**: An dessen Stelle
steht das freie OpenBIOS. Der [Creator](../tools/gdicreator/README.md#playstation-1) macht aus deinen eigenen Discs und Programmen eine
Dreamcast-Disc, auch viele auf einmal. Spieldaten liegen nicht im Repository.

```sh
python tools/gdicreator/gdicreator.py DISC_ODER_ORDNER --playstation ZIEL --gdi
python tools/gdicreator/gdicreator.py --playstation ZIEL --cdi          # ohne Spiel, für originale PlayStation-CDs
```

Lesbar sind CUE mit BIN, CCD mit IMG, einzelne ISO-, BIN- und IMG-Dateien und Programme (PS-X EXE), auch in ZIP-Dateien. Musik der Disc bleibt
Musik der Disc.

## Tempo

@@SPEED@@

## Disc wechseln

Im Menü öffnet „Disc wechseln“ den Deckel der nachgebildeten PlayStation, tauscht die Disc gegen eine andere desselben Images und schließt ihn
wieder. Das Programm merkt den Wechsel wie auf dem Original. `tests/swap.sh` prüft das mit einem eigenen PlayStation-Programm: hin, zurück,
und die Musikspur der zweiten Disc.

Eine Disc ohne Spiel fragt nach einer originalen CD: Deckel auf, CD hinein, Deckel zu. So lässt sich auch ein laufendes Spiel auf die nächste
Disc bringen. **Dieser Weg ist nicht geprüft**, Flycast kennt keine solchen CDs.

## Bedienung

| Dreamcast | PlayStation |
|---|---|
| A, B, X, Y | Kreuz, Kreis, Quadrat, Dreieck |
| L, R | L1, R1 (im Menü auch L2, R2) |
| Start | Start |
| Start + A | Select |
| Start + L, Start + R | das andere Paar, L2, R2 |
| Start + X, Start + B | L3, R3 |
| Start + Stick | rechter Stick |
| L + R + Start | Menü |

Der Stick wirkt wie das Steuerkreuz oder als analoger Stick, je nach Menü. Bis zu vier Controller, Maus und Vibration gehen. Die Speicherkarte jedes
Titels liegt gepackt auf der VMU, `tests/card.sh` prüft Schreiben, Ausschalten und Lesen. Texte auf Deutsch oder Englisch, je nach Sprache
der Konsole.

Menü: weiter, Disc wechseln, Tasten, Stick, Vibration, Prozessor, neu starten, anderes Programm.

## Technik

| Teil | Lösung |
|---|---|
| Prozessor | Recompiler Lightrec mit GNU Lightning nach SH-4. Das RAM der PlayStation liegt über die MMU an seinen Adressen |
| Takt | Kommt der SH-4 nicht nach, sinkt der Takt des nachgebildeten Prozessors, bis auf 40 %. Das Spiel läuft dann im richtigen Tempo weiter, zeigt aber weniger Bilder. Im Menü abschaltbar |
| Warten | Schleifen, die nur auf das Bild oder das Laufwerk warten, werden übersprungen (`sys/idle.c`) |
| 3D-Rechnung (GTE) | mit den Matrixbefehlen des SH-4 (`sys/fast.c`, `gte_sh4.S`), `tests/gte.sh` vergleicht mit dem Original von PCSX |
| Grafik | Der PowerVR zeichnet (`sys/pvr.c`), eine Szene je Bild des Programms. Fertige Bilder gehen nicht ins VRAM der PlayStation zurück: Effekte, die ihr eigenes Bild weiterverwenden, können fehlen |
| Ton | alle 24 Stimmen spielt der AICA (`sys/sound.c`) |
| Laufwerk | `sys/disc.c`, liest voraus und spielt Musikspuren direkt von der Disc |
| BIOS | OpenBIOS |

## Bekannte Grenzen

- Nur in Flycast getestet, nicht auf einer echten Dreamcast. Flycast bildet den Cache des SH-4 kaum nach, die Konsole ist wahrscheinlich langsamer
- Getestet sind Homebrew und Demos. Vollversionen gekaufter Spiele sind nicht geprüft
- Beim ersten Betreten einer Szene ruckelt es, solange der Recompiler neuen Code übersetzt
@@LIMITS@@

## Getestete Titel

@@LIST@@

## Bauen und testen

```sh
source $KOS_BASE/environ.sh
make -C playstation             # build/playstation/playstation.elf
make -C playstation creator     # Programm und Startsektor für den Creator
make -C playstation NAME=-t STATS=1
playstation/tests/run.sh IMAGE ORDNER SEKUNDEN
```

## Herkunft und Lizenzen

Dreamcast-Port: Pascal Papara. Grundlage ist [Bloom](https://github.com/pcercuei/bloom) von Paul Cercueil (GPL v2) mit PCSX-ReARMed (GPL v2 oder neuer),
Lightrec (LGPL v2.1 oder neuer), GNU Lightning (LGPL v3 oder neuer), zlib und OpenBIOS von PCSX-Redux (MIT). Was woher kommt, steht in
[engine/bloom/UPSTREAM](../engine/bloom/UPSTREAM).

Ein offener Punkt, den schon Bloom selbst hat: Dessen eigene Dateien stehen nur unter der GPL v2, GNU Lightning unter der LGPL v3. Nach Ansicht der FSF
passen diese beiden nicht in ein Programm. Wer den Emulator weitergibt, sollte das wissen.

PlayStation ist eine Marke von Sony. Dieses Projekt hat mit Sony nichts zu tun.
