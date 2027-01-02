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
| Tempo im Mittel über den ganzen Lauf | 74 % | 85 % |
| Titel, die meistens (Median) mindestens 95 % halten | 45 | 77 |
| meistens mindestens 80 % | 78 | 96 |
| Takt des nachgebildeten Prozessors im Mittel | 68 % | 82 % |

Der Mittelwert ist niedriger als der Median, weil Starten und Laden mitzählen: Da übersetzt der Recompiler, und es ruckelt.

**Homebrew:** 424 Titel und Technik-Demos für die Net Yaroze, je rund zehn Sekunden, Median der einzelnen Sekunden:

| | Titel |
|---|---|
| gestartet | 424 |
| zeigen ein Bild | 397 |
| davon mindestens 99 % Tempo | 306 |
| mindestens 95 % | 331 |
| mindestens 80 % | 374 |
| am Ende ohne gesenkten Takt | 259 |

„Tempo“ heißt: Das Programm läuft so schnell wie auf dem Original. Reicht die Rechenzeit nicht, senkt der Emulator den Takt des nachgebildeten
Prozessors. Dann bleibt das Tempo, aber das Programm zeigt weniger Bilder je Sekunde. Bei 109 der Homebrew-Titel lag der Takt am Ende unter 60 %.
Der Homebrew-Test erreicht oft nur das Titelbild.

Diese Zahlen und die Listen unten sind mit Flycasts Einstellung `RenderToTextureBuffer=yes` gemessen. Ein zweiter Lauf mit der Standardeinstellung ergab
fast dasselbe: Demos 103 mit Bild, 76 und 96 Titel, 85 % Tempo, 82 % Takt; Homebrew 397 mit Bild, davon 317, 336 und 377 Titel.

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
| Grafik | Der PowerVR zeichnet (`sys/gpu_*.c`, `sys/video.c`). Texturen bleiben Indizes mit Palette und werden in Stücken von 32 x 32 geladen. Fertige Bilder dienen wieder als Textur, und was ein Programm davon zurückliest, kommt ins VRAM der PlayStation. Aufbau: [PROVENANCE.md](PROVENANCE.md) |
| Ton | alle 24 Stimmen spielt der AICA (`sys/sound.c`) |
| Laufwerk | `sys/disc.c`, liest voraus und spielt Musikspuren direkt von der Disc |
| BIOS | OpenBIOS |

## Bekannte Grenzen

- Nur in Flycast getestet, nicht auf einer echten Dreamcast. Flycast bildet den Cache des SH-4 kaum nach, die Konsole ist wahrscheinlich langsamer
- Getestet sind Homebrew und Demos. Vollversionen gekaufter Spiele sind nicht geprüft
- Beim ersten Betreten einer Szene ruckelt es, solange der Recompiler neuen Code übersetzt
- Viele Programme für die Net Yaroze beenden sich mit START oder SELECT. Der Emulator startet sie dann neu
- 27 Homebrew-Titel zeigen kein Bild. Den meisten fehlen im Archiv ihre Klang- oder Bilddateien, bei einigen ist die Ursache offen. Bei DEMOS fehlt
  die Fehlermeldung, die das Programm zeigen will
- PSYCHO bemalt das ganze VRAM und zeigt dann dessen Mitte. Der Renderer kennt nur Flächen von der Größe eines Bildes, sie bleibt schwarz
- Die Demo ONE endet, wenn man den Vorspann überspringt. Ob das am Programm liegt, ist offen
- Von den Demos zeigt CKROES kein Bild. Die langsamsten sind REDALERT, E1PNT, MHPB, GRINCH und UNHOLY
- Magic Castle bleibt nach rund 800 Bildern fast stehen, die Ursache ist nicht gefunden
- Bilder in 640x480 und sehr viele Vielecke bremsen am meisten

## Getestete Titel

**Demos gekaufter Spiele (104)**, mit dem mittleren Tempo des ganzen Laufs in Prozent. Kurznamen nach den Ordnern der Demo-Discs:
MTVB 100, TOMBA 100, EINHAND 99, TD4 99, TDOR3 99, DUKE 98, STARTREK 98, TETRIS 97, THQ 97, IQ 96, PITFALL 96, GRIND 95, KART 95, KIDZ 95,
MRDEMO 95, PURERIDE 95, SCARS 95, SOCCER98 95, OB 94, RASETSU 94, SPDRACER 94, HOTSHOTS 93, TTUBBY 93, VX161 93, ENGDEMO 92, MR2 92, JPB 91,
KLONOA 91, SYN2 91, TOMB1 91, BR2 90, TCAR 90, BB2000 89, CHOCOBO 89, DOA 89, WARZONE 89, HSG2 88, N2O 88, RIDGE4 88, TENCHU2 88, DRIVER2 87,
FFORCE 87, GS 87, LOD 87, STARWARS 87, MADDEN00 86, MASTERS 86, MRDRILL 86, PROSKATE 86, RUGRATS 86, WCW 86, BALLIST 85, CKROES 85, FROGGER 85,
GEKIDO 85, ONE 85, PROSKAT2 85, SILENTH 85, FORSAKEN 84, MOTOX 84, TARZAN 84, TR4 84, UJL 84, CROC2 83, GBREAK98 83, SKATE27 83, GEX3D 82,
MADDEN01 82, PTTR 82, ROLLCAGE 82, TOMB2 82, BLAST 81, BUSHIDO 81, GITS 81, SYN 81, TAIFU 81, PARAPPA 80, THUNDER 80, CART 79, TOMBA2 79, BLASTO 78,
GT1 78, WWF 78, GAMEDAY98 77, USADEMO 77, BMX 76, MLB2000 76, MLB2001 76, V8 76, JETMOTO2 75, GKNIGHT 74, SPYRO 73, CB4 72, DD1 72, JD 71, APOC 69,
DINO 69, GT2 69, MOTORACE 69, UNHOLY 68, GRINCH 65, MHPB 63, E1PNT 50, REDALERT 45

**Homebrew.** Dateinamen der Programme aus den frei verteilten Net-Yaroze-Sammlungen, `_83`, `_12`, `_14` sind andere Fassungen.

**Mindestens 95 % Tempo (331):**
2DDEMO, 3DRA, 3DSPRITE, 3DTHING, 4OTHELLO, ALIEN, ANDA, ANIMECHR, AOZORA, APEX, ARENA, ATOC_14, ATOG, AWSE, BABY, BAKU3, BALL, BANJO, BARRY,
BEET, BG, BILLS110, BLACKW, BLASTER, BLOCK, BLOODLUS, BMIRROR, BOM, BOMB96, BOT1, BOUNCE, BOXGAME, BREACH, BREACH_83, BREAK3D, BREAKOUT,
BRNDEAD, BTS, BUGZ, C10_1, C10_16, C10_8, C1_1, C1_2, C1_3, C1_4, C1_5, C1_6, C2_9, C4_5, C5_3, C7_3, C8_1, CARDEM, CHROME, CLONE, COMEDIAN,
COMM, CONNECT4, COS11, CUBE, DATABUGS, DEFENDER, DEFENDER_83, DEMOS_12, DIVER, DOOM1, DOT, DOWNFALL, DRONE, DTOJ_14, DYDDEM01, DYDREF01,
DYDTST01, DYDTST02, D_CACHE, EARTH, EARTH_P, EMOTION, EMOTION_83, ENGINE, ENGINE3D, ESCAPE, ESCAPE11, EXON, EXPLODE, E_MAP, FAIRY, FATAL,
FIGHTER, FINAL, FIRE, FIREDEMO, FLAME, FLOOD, FLOWER3, FLY, FM, FONE, FOREST, FOREST_83, FRACER, FRACER_83, FTPTEST, FUNKY, GALLIX, GAME1,
GEM, GENSIR, GLINTBOX, GOLF, GUN, GUNM, G_ANIME, G_MAP2, G_SE4, HARDB, HARDWIRE, HASIRE86, HASIRE_2, HB, HELI, HENAPON, HHMD0001, HIJUMP,
HILLPEN, HIROQ, HITPS, HOMERSEZ, HOUSE, HSFK, HSFK2, HTOR_12, INBOUND1, INVADERB, INVADERC, INVADERS, INVADERS_14, KAMESTGT, KAMIXMC,
KAN1220, KATAPILA, KATARSIS, KBO3D06, KBOACP01, KBOFRU03, KBOIKA01, KBOPZL01, KINGYO00, KORO, KTOR_14, KUMA, KUNTI97, LABYRIN, LAYD010,
LEECHES, LINE, LOM, LONELY, LOOTER, LOOTER_83, L_BG01, MAI, MAIN, MAIN_12, MANIC, MANIC_83, MAP, MATLIN01, MGPS, MICAR04, MICRODEM, MIMER,
MIMET, MINEFLD, MINIC, MISSING, MISSING_12, MO96SUM, MODEL1, MODEL2, MOKU, MORPH, MORPHJV, MOTCAP, MUD, MYFLOWER, NAMEC, NEGIMU, NINJA, ODEN,
OHIME, OLDTVGM, OTHELLO, OYAJI, PANIC, PENGUINX, PING, PINGPING, PING_83, PIXIES, PLADEL, PLASMA, PLASMA2, PLASMAMV, PLATFORM, POISON,
POKECON, POK_FIX, PONGANA, PRODEMO, PSYCHO, PYON, PYON3D, QUICKD, R3, RACE2, RAKUGAKI, REDGREEN, RICK, RICOCHET, ROBOT, ROG00, ROG03, ROLLER,
ROLLERC, RON829, ROTATE, RPG, RTON, RUNAWAY, RYEPAL, SABUANI2, SEDE, SF, SHADEBOB, SHOOT, SHORT, SION, SMEG101, SN095, SNAKE, SNDCUBE,
SPACEGUY, SPACIES, SPEEK1, SPY, SQUEAK, SSNAIL, SSTARS, STARDUST, STARSW, START, START_12, STEP10, STEP4, STEP5, STEP7, STEP8, STEP9,
STOZ_14, SURVIVAL, SV, T11, TAMA, TANK, TANKTAO, TANTANK, TANX2, TETRIS, TETRISRB, THING, THOHO, TKDAN, TMDV, TOMOMI, TP1250TE, TRACKNNF,
TRISIS, TUNELFIN, TUNNEL, TUT1, TUT2, TUT6, TUT7, TUTO, TUTO0, TUTO1, TUTO13, TUTO14, TUTO18, TUTO2, TUTO2_14, TUTO3, TUTO3_14, TUTO4,
TUTO4_14, TUTO5, TUTO55, TUTO56, TUTO7, TW2, TWANGO, T_TANK2A, UCH630, UCH_SHAD, UNRED, URACE3, VELENG, VHEDIT10, VTRCLP, WABBIT, WALZ, WAR,
WAVE3D, WIRE, WIRES, WIZ1, WME, WNFS_T2, WSTG_TV3, WVTST, YAKATA, YAROID, YAROZE, YAROZE2, YFRUST, Z2NTSC, Z2PAL, ZELTIC, ZEROONE

**Darunter (66), Median in Prozent:**
MAING 95, BLOCKOUT 94, HUNGRY 94, JEFF 94, RACE2_2 94, SCLXDEMO 94, CRYSTAL3 93, G_F01 93, MAIND 93, TUTO1_14 93, TW 93, BALLS 92, CAR 92,
FADE2 91, PD961207 91, CUBE_14 90, ANIKI 88, C10_22 88, FLOWER 88, ITSLOVE 88, ROLLER_83 88, SECOND 88, VEGRALLY 88, CART 87, L_CTB11 87,
MOT001 87, SPLIT 87, SSHUTTLE 87, TUT16 87, FREEFALL 86, NBLLDEMO 86, TENTACLE 86, WW 86, BLOW 85, FF3D 84, S01TEST 84, SG2 84, HHPD0002 83,
DINO 82, GR_01 82, TMDV5 82, ZERO 80, ZERO_12 80, MANICR 78, TUTO13_14 78, ASS10 77, OBLIGAT 77, PSX_YG 77, TUTO15 77, ORIENT 76, PSX 76,
SSTORM 76, KBOPIC01 75, TMDDEMO 75, SOBOK 72, PAINTCAR 70, GASGAR 69, MADOKA 68, JUNGLE 67, LANDER 67, RBGAME 66, TW1 66, COMEBAA 59,
TUTO6 59, SENPON 54, GD010 42

**Kein Bild (27):**
AFTK, ATOC, ATOG_12, COLLAGE, DEMO, DEMOS, DEMO_12, DRAPAS2, DTOJ, HTOR, KDF010, KRWIRE, KTOR, KYURI, LAYD020, LAYD100, MACHI, MAIN_83, MAIN_YG,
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

Dreamcast-Port: Pascal Papara. Die Dateien in `sys` stehen unter der GPL v2 oder neuer. Dazu kommen PCSX-ReARMed (GPL v2 oder neuer),
Lightrec (LGPL v2.1 oder neuer), GNU Lightning (LGPL v3 oder neuer), zlib und OpenBIOS von PCSX-Redux (MIT). Was woher kommt, steht in
[engine/bloom/UPSTREAM](../engine/bloom/UPSTREAM).

Frühere Fassungen benutzten Dateien aus Bloom von Paul Cercueil, die nur unter der GPL v2 stehen. Sie sind ersetzt, ohne sie dabei anzusehen: Renderer,
Speicheraufteilung, Bindeglied zu PCSX, Controller und Start, siehe [PROVENANCE.md](PROVENANCE.md). GNU Lightning steht unter der LGPL v3, das fertige
Programm ist deshalb als Ganzes unter der GPL v3 weiterzugeben.

PlayStation ist eine Marke von Sony. Dieses Projekt hat mit Sony nichts zu tun.
