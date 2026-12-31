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

Volles Tempo ist das Ziel, aber nicht überall erreicht. Gemessen in Flycast über 393 Homebrew-Titel und Technik-Demos für die Net Yaroze, je rund
zehn Sekunden mit Tastendrücken, Median der einzelnen Sekunden:

| | Titel |
|---|---|
| gestartet | 393 |
| zeigen ein Bild | 375 |
| davon mindestens 99 % Tempo | 309 |
| mindestens 95 % | 331 |
| mindestens 80 % | 360 |
| am Ende ohne gesenkten Takt | 229 |

„Tempo“ heißt: Das Programm läuft so schnell wie auf dem Original. Reicht die Rechenzeit nicht, senkt der Emulator den Takt des nachgebildeten
Prozessors. Dann bleibt das Tempo, aber das Programm zeigt weniger Bilder je Sekunde. Bei 93 der Titel lag der Takt am Ende unter 60 %.

Der Test erreicht oft nur das Titelbild. In 44 ausgewählten Szenen, meist mitten im Spiel, hielten 27 mindestens 95 % Tempo, die langsamste 52 %.
Gebremst wird vor allem beim Betreten einer Szene und bei viel 3D.

Vier ganze Discs liefen ebenfalls: eine Spielesammlung, ein Spiel (PAL), Magic Castle und eine Demo-Disc
für Kunden. Aufwendige 3D-Spiele dieser Demo-Disc erreichen meist nur 60 bis 100 % bei gesenktem Takt, etwa 15 Bilder je Sekunde.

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
- Viele Programme für die Net Yaroze beenden sich mit START oder SELECT. Der Emulator startet sie dann neu
- 18 Titel zeigen kein Bild. Den meisten fehlen im Archiv ihre Klang- oder Bilddateien, bei einigen ist die Ursache offen
- Magic Castle bleibt nach rund 800 Bildern fast stehen, die Ursache ist nicht gefunden
- Bilder in 640x480 und sehr viele Vielecke bremsen am meisten

## Getestete Titel

Dateinamen der Programme aus den frei verteilten Net-Yaroze-Sammlungen, `_83`, `_12`, `_14` sind andere Fassungen.

**Mindestens 95 % Tempo (331):**
2DDEMO, 3DRA, 3DSPRITE, 3DTHING, 4OTHELLO, ALIEN, ANDA, ANIKI, ANIMECHR, AOZORA, APEX, ARENA, AWSE, BABY, BAKU3, BALL, BANJO, BARRY, BG,
BILLS110, BLACKW, BLASTER, BLOCK, BLOCKOUT, BLOODLUS, BMIRROR, BOM, BOMB96, BOT1, BOUNCE, BOXGAME, BREACH, BREACH_83, BREAK3D, BREAKOUT,
BRNDEAD, BTS, BUGZ, C10_1, C10_16, C10_22, C10_8, C1_1, C1_2, C1_3, C1_4, C1_5, C1_6, C2_9, C4_5, C5_3, C7_3, C8_1, CAR, CARDEM, CHROME,
CLONE, COMEDIAN, COMM, CONNECT4, COS11, CUBE, DATABUGS, DEFENDER, DEFENDER_83, DIVER, DOOM1, DOT, DOWNFALL, DRONE, DYDREF01, DYDTST01,
D_CACHE, EARTH, EARTH_P, EMOTION, EMOTION_83, ENGINE, ENGINE3D, ESCAPE, ESCAPE11, EXON, EXPLODE, E_MAP, FADE2, FAIRY, FATAL, FF3D, FIGHTER,
FINAL, FIRE, FIREDEMO, FLAME, FLOOD, FLOWER, FLOWER3, FLY, FM, FOREST, FOREST_83, FRACER, FRACER_83, FREEFALL, FTPTEST, FUNKY, GALLIX,
GAME1, GD010, GEM, GENSIR, GLINTBOX, GOLF, GUN, GUNM, G_ANIME, G_F01, G_MAP2, G_SE4, HARDB, HARDWIRE, HASIRE86, HASIRE_2, HB, HELI, HENAPON,
HHMD0001, HIJUMP, HILLPEN, HIROQ, HITPS, HOMERSEZ, HOUSE, HSFK, HSFK2, HUNGRY, INBOUND1, INVADERB, INVADERC, INVADERS, INVADERS_14, JEFF,
KAMESTGT, KAMIXMC, KAN1220, KATAPILA, KATARSIS, KBO3D06, KBOACP01, KBOFRU03, KBOIKA01, KBOPZL01, KINGYO00, KORO, KUMA, KUNTI97, LABYRIN,
LANDER, LAYD010, LEECHES, LINE, LOM, LONELY, LOOTER, LOOTER_83, L_BG01, MAI, MANIC, MANICR, MANIC_83, MAP, MATLIN01, MICAR04, MICRODEM,
MIMER, MIMET, MINEFLD, MINIC, MO96SUM, MODEL1, MODEL2, MOKU, MORPH, MORPHJV, MOTCAP, MUD, MYFLOWER, NAMEC, NEGIMU, NINJA, OBLIGAT, ODEN,
OHIME, OLDTVGM, OTHELLO, OYAJI, PAINTCAR, PANIC, PENGUINX, PING, PINGPING, PING_83, PIXIES, PLADEL, PLASMA, PLASMA2, PLASMAMV, PLATFORM,
POISON, POKECON, POK_FIX, PONGANA, PRODEMO, PYON, QUICKD, R3, RACE2, RACE2_2, RAKUGAKI, REDGREEN, RICK, RICOCHET, ROBOT, ROG00, ROG03,
ROLLER, ROLLERC, ROLLER_83, RON829, ROTATE, RPG, RTON, RUNAWAY, S01TEST, SABUANI2, SCLXDEMO, SECOND, SEDE, SF, SHADEBOB, SHOOT, SHORT, SION,
SMEG101, SN095, SNAKE, SNDCUBE, SPACEGUY, SPACIES, SPEEK1, SPLIT, SPY, SQUEAK, SSNAIL, SSTARS, SSTORM, STARDUST, STARSW, STEP10, STEP4,
STEP5, STEP7, STEP8, STEP9, SURVIVAL, SV, T11, TAMA, TANK, TANKTAO, TANTANK, TANX2, TETRIS, TETRISRB, THING, THOHO, TKDAN, TMDV, TOMOMI,
TP1250TE, TRACKNNF, TRISIS, TUNELFIN, TUNNEL, TUT1, TUT16, TUT2, TUT6, TUT7, TUTO, TUTO0, TUTO1, TUTO13, TUTO14, TUTO18, TUTO2, TUTO2_14,
TUTO3, TUTO3_14, TUTO4, TUTO4_14, TUTO5, TUTO55, TUTO56, TUTO7, TW, TW2, TWANGO, T_TANK2A, UCH630, UCH_SHAD, UNRED, VELENG, VHEDIT10,
VTRCLP, WABBIT, WALZ, WAR, WIRE, WIRES, WIZ1, WME, WNFS_T2, WSTG_TV3, WVTST, YAKATA, YAROID, YFRUST, Z2NTSC, Z2PAL, ZELTIC, ZEROONE

**Darunter (44), Median in Prozent:**
CRYSTAL3 94, DYDDEM01 94, RYEPAL 94, PYON3D 90, BALLS 88, FONE 88, URACE3 88, VEGRALLY 88, CART 87, KBOPIC01 87, MOT001 87, DYDTST02 86,
NBLLDEMO 86, SSHUTTLE 86, TENTACLE 86, TUTO1_14 86, CUBE_14 85, ITSLOVE 85, BLOW 84, HHPD0002 84, SG2 84, ASS10 83, L_CTB11 83, PD961207 83,
WW 82, DINO 81, GR_01 81, JUNGLE 81, TMDV5 80, ORIENT 79, TUTO13_14 79, TUTO15 77, TMDDEMO 74, SOBOK 73, WAVE3D 72, GASGAR 69, MADOKA 69,
TW1 67, COMEBAA 65, RBGAME 65, SENPON 65, TUTO6 59, ZERO 49, ZERO_12 49

**Kein Bild (18):**
AFTK, BEET, COLLAGE, DRAPAS2, KDF010, KRWIRE, KYURI, LAYD020, LAYD100, MACHI, PSYCHO, SAMPLE2, SAMPLE3, STG01_10, TMNEW2, UCHPZL2, UCH_RON,
UP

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
