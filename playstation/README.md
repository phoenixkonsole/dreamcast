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

Volles Tempo ist das Ziel, aber nicht überall erreicht. Alles ist in Flycast gemessen, mit Tastendrücken.

**Demos gekaufter Spiele:** 104 Demos von 24 Demo-Discs, je 32 Sekunden vom Start an, also mit Laden, Filmen und Spielen:

| | vorher | jetzt |
|---|---|---|
| zeigen ein Bild | 97 | 103 |
| Tempo im Mittel über den ganzen Lauf | 74 % | 84 % |
| Titel, die meistens (Median) mindestens 95 % halten | 45 | 77 |
| meistens mindestens 80 % | 78 | 99 |
| Takt des nachgebildeten Prozessors im Mittel | 68 % | 82 % |

Der Mittelwert ist niedriger als der Median, weil Starten und Laden mitzählen: Da übersetzt der Recompiler, und es ruckelt.

**Homebrew:** 424 Titel und Technik-Demos für die Net Yaroze, je rund zehn Sekunden, Median der einzelnen Sekunden:

| | Titel |
|---|---|
| gestartet | 424 |
| zeigen ein Bild | 398 |
| davon mindestens 99 % Tempo | 314 |
| mindestens 95 % | 336 |
| mindestens 80 % | 374 |
| am Ende ohne gesenkten Takt | 247 |

„Tempo“ heißt: Das Programm läuft so schnell wie auf dem Original. Reicht die Rechenzeit nicht, senkt der Emulator den Takt des nachgebildeten
Prozessors. Dann bleibt das Tempo, aber das Programm zeigt weniger Bilder je Sekunde. Bei 99 der Homebrew-Titel lag der Takt am Ende unter 60 %.
Der Homebrew-Test erreicht oft nur das Titelbild.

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
- 26 Homebrew-Titel zeigen kein Bild. Den meisten fehlen im Archiv ihre Klang- oder Bilddateien, bei einigen ist die Ursache offen
- Von den Demos zeigt CKROES kein Bild. Die langsamsten sind REDALERT, E1PNT, GRINCH, MHPB, MOTORACE und UNHOLY
- Das Ladebild von Fighting Force ist verschoben, weil das Programm mitten im Bild die Auflösung wechselt
- Magic Castle bleibt nach rund 800 Bildern fast stehen, die Ursache ist nicht gefunden
- Bilder in 640x480 und sehr viele Vielecke bremsen am meisten

## Getestete Titel

**Demos gekaufter Spiele (104)**, mit dem mittleren Tempo des ganzen Laufs in Prozent. Kurznamen nach den Ordnern der Demo-Discs:
MTVB 100, TOMBA 100, DUKE 99, TD4 99, TDOR3 99, STARTREK 98, SCARS 97, THQ 97, GRIND 95, IQ 95, KIDZ 95, MRDEMO 95, PITFALL 95, PURERIDE
95, SOCCER98 95, EINHAND 94, KART 94, OB 94, CKROES 93, RASETSU 93, TTUBBY 93, VX161 93, HOTSHOTS 92, MR2 92, JPB 91, TOMB1 91, ENGDEMO 90,
KLONOA 90, SPDRACER 90, BR2 89, RUGRATS 89, TCAR 89, BB2000 88, TENCHU2 88, WARZONE 88, GT2 87, LOD 87, N2O 87, ONE 87, STARWARS 87, SYN2
87, TETRIS 87, CHOCOBO 86, DINO 86, FFORCE 86, GS 86, HSG2 86, PROSKATE 86, CART 85, DRIVER2 85, MRDRILL 85, PARAPPA 85, PROSKAT2 85,
TARZAN 85, BALLIST 84, DOA 84, FORSAKEN 84, MASTERS 84, RIDGE4 84, SILENTH 84, WCW 84, MADDEN00 83, MOTOX 83, PTTR 83, TAIFU 83, TR4 83,
UJL 83, GEKIDO 82, SKATE27 82, WWF 82, CROC2 81, MADDEN01 81, TOMBA2 81, GBREAK98 80, SYN 80, TOMB2 80, BMX 79, BUSHIDO 79, FROGGER 79,
ROLLCAGE 79, BLAST 78, BLASTO 78, V8 78, GITS 77, GT1 77, MLB2001 76, USADEMO 76, JETMOTO2 75, MLB2000 75, CB4 73, GAMEDAY98 73, GEX3D 73,
APOC 72, DD1 72, JD 72, GKNIGHT 71, THUNDER 71, SPYRO 70, UNHOLY 67, MOTORACE 65, MHPB 63, GRINCH 62, E1PNT 54, REDALERT 40

**Homebrew.** Dateinamen der Programme aus den frei verteilten Net-Yaroze-Sammlungen, `_83`, `_12`, `_14` sind andere Fassungen.

**Mindestens 95 % Tempo (336):**
2DDEMO, 3DRA, 3DSPRITE, 3DTHING, 4OTHELLO, ALIEN, ANDA, ANIKI, ANIMECHR, AOZORA, ARENA, ATOC_14, ATOG, AWSE, BABY, BAKU3, BALL, BALLS,
BANJO, BARRY, BEET, BG, BILLS110, BLACKW, BLASTER, BLOCK, BLOCKOUT, BLOODLUS, BMIRROR, BOM, BOMB96, BOT1, BOUNCE, BOXGAME, BREACH,
BREACH_83, BREAK3D, BREAKOUT, BRNDEAD, BTS, BUGZ, C10_1, C10_16, C10_8, C1_1, C1_2, C1_3, C1_4, C1_5, C1_6, C2_9, C4_5, C5_3, C7_3, C8_1,
CAR, CARDEM, CHROME, CLONE, COMEDIAN, CONNECT4, COS11, CUBE, DATABUGS, DEFENDER, DEFENDER_83, DEMOS, DEMOS_12, DIVER, DOOM1, DOT, DOWNFALL,
DRONE, DTOJ_14, DYDREF01, DYDTST01, DYDTST02, D_CACHE, EARTH, EARTH_P, EMOTION, EMOTION_83, ENGINE, ENGINE3D, ESCAPE, ESCAPE11, EXON,
EXPLODE, E_MAP, FADE2, FAIRY, FATAL, FIGHTER, FINAL, FIRE, FIREDEMO, FLAME, FLOOD, FLOWER3, FLY, FM, FONE, FOREST, FOREST_83, FRACER,
FRACER_83, FREEFALL, FTPTEST, FUNKY, GALLIX, GAME1, GEM, GENSIR, GLINTBOX, GOLF, GUN, GUNM, G_ANIME, G_MAP2, G_SE4, HARDB, HARDWIRE,
HASIRE86, HASIRE_2, HB, HELI, HENAPON, HHMD0001, HIJUMP, HILLPEN, HIROQ, HITPS, HOMERSEZ, HOUSE, HSFK2, HTOR_12, INBOUND1, INVADERB,
INVADERC, INVADERS, INVADERS_14, JEFF, KAMESTGT, KAMIXMC, KAN1220, KATAPILA, KATARSIS, KBO3D06, KBOACP01, KBOFRU03, KBOIKA01, KBOPZL01,
KINGYO00, KORO, KTOR_14, KUMA, KUNTI97, LABYRIN, LANDER, LAYD010, LEECHES, LINE, LOM, LONELY, LOOTER, LOOTER_83, L_BG01, MADOKA, MAI, MAIN,
MAIND, MAING, MAIN_YG, MANIC, MANIC_83, MAP, MATLIN01, MGPS, MICAR04, MICRODEM, MIMER, MIMET, MINEFLD, MINIC, MISSING, MISSING_12, MO96SUM,
MODEL1, MODEL2, MOKU, MORPH, MORPHJV, MOTCAP, MUD, NAMEC, NEGIMU, NINJA, ODEN, OHIME, OLDTVGM, OTHELLO, OYAJI, PAINTCAR, PANIC, PENGUINX,
PING, PINGPING, PING_83, PIXIES, PLADEL, PLASMA, PLASMA2, PLASMAMV, PLATFORM, POISON, POKECON, POK_FIX, PONGANA, PRODEMO, PSYCHO, PYON,
QUICKD, R3, RACE2, RAKUGAKI, REDGREEN, RICK, RICOCHET, ROBOT, ROG00, ROG03, ROLLER, ROLLERC, ROLLER_83, RON829, ROTATE, RPG, RTON, RUNAWAY,
SABUANI2, SCLXDEMO, SEDE, SF, SHADEBOB, SHOOT, SHORT, SION, SN095, SNAKE, SNDCUBE, SPACEGUY, SPACIES, SPEEK1, SPY, SQUEAK, SSNAIL, SSTARS,
STARDUST, STARSW, START, START_12, STEP10, STEP4, STEP5, STEP7, STEP8, STEP9, STOZ_14, SURVIVAL, SV, T11, TAMA, TANK, TANTANK, TANX2,
TETRIS, TETRISRB, THING, THOHO, TKDAN, TMDV, TOMOMI, TP1250TE, TRACKNNF, TRISIS, TUNELFIN, TUNNEL, TUT1, TUT16, TUT2, TUT6, TUT7, TUTO,
TUTO0, TUTO1, TUTO13, TUTO14, TUTO18, TUTO2, TUTO3, TUTO3_14, TUTO4, TUTO4_14, TUTO5, TUTO55, TUTO56, TUTO7, TW, TW2, TWANGO, T_TANK2A,
UCH630, UCH_SHAD, UNRED, VEGRALLY, VELENG, VHEDIT10, VTRCLP, WABBIT, WALZ, WAR, WIRE, WIRES, WIZ1, WME, WNFS_T2, WSTG_TV3, WVTST, YAKATA,
YAROID, YAROZE, YAROZE2, YFRUST, Z2PAL, ZELTIC, ZEROONE

**Darunter (62), Median in Prozent:**
COMM 94, TUTO2_14 94, Z2NTSC 94, APEX 93, DYDDEM01 93, HUNGRY 93, MAIN_12 93, SPLIT 93, TANKTAO 93, FLOWER 92, HSFK 92, RACE2_2 92,
CRYSTAL3 91, FF3D 91, G_F01 91, MANICR 91, RYEPAL 91, S01TEST 89, SECOND 89, C10_22 88, CUBE_14 88, CART 87, MYFLOWER 87, SMEG101 86,
OBLIGAT 85, TENTACLE 85, PD961207 84, TUTO1_14 83, KBOPIC01 82, NBLLDEMO 82, PYON3D 82, SG2 82, URACE3 82, BLOW 81, HHPD0002 81, SSHUTTLE
80, SSTORM 80, ZERO 80, L_CTB11 79, DINO 78, GR_01 78, ZERO_12 78, ASS10 77, TMDV5 76, WW 75, MOT001 74, ORIENT 74, TUTO13_14 74, TUTO15
73, TMDDEMO 70, WAVE3D 70, SOBOK 69, JUNGLE 68, GASGAR 64, SENPON 62, RBGAME 61, TW1 61, COMEBAA 57, GD010 55, TUTO6 55, PSX 54, PSX_YG 54

**Kein Bild (26):**
AFTK, ATOC, ATOG_12, COLLAGE, DEMO, DEMO_12, DRAPAS2, DTOJ, HTOR, ITSLOVE, KDF010, KRWIRE, KTOR, KYURI, LAYD020, LAYD100, MACHI, MAIN_83,
SAMPLE2, SAMPLE3, STG01_10, STOZ, TMNEW2, UCHPZL2, UCH_RON, UP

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
