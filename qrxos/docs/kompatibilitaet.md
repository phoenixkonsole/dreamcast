# Kompatibilität von QRX OS One für Dreamcast

Geprüft im Emulator Flycast mit 16 MB Speicher, nicht auf einer echten Konsole. Geprüft ist, ob ein
Programm startet und was es dann zeigt, nicht jede Funktion.

## Demos bekannter Windows-Spiele

| Spiel (Demo) | Ergebnis | Tempo |
|---|---|---|
| Doom 95 | Spiel mit Ton und Musik (MIDI): gehen, drehen, schießen | 24 bis 36 Bilder/s in 640 × 400 (ohne `-v`), am Levelanfang 26 |
| WinQuake | Demolauf im Spiel, mit `-dibonly -nosound -nojoy -width 320 -height 240 -heapsize 6400` | 1 bis 2 Bilder/s im Spiel |
| Sonic 3D Blast | Titel, Menü, Beginn des ersten Levels | 30 Bilder/s im Menü |
| Norse by Norse West | Titel, Menü, Geschichte | 27 bis 31 Bilder/s |
| The Neverhood | erster Raum | Vorspann 24, im Raum 2 Bilder/s, beim Laden Pausen |
| Full Tilt! Space Cadet | spielbar, mit Ton; Musik über „Options, Music“ | nicht gemessen |
| Lemmings Paintball | läuft nicht: findet seinen Registrierungseintrag nicht | – |

Gemessen in Flycast mit Protokollausgabe (`qrx-win32 -v`), Doom 95 mit `-fps`. Flycast bildet weder die
Wartezeiten des Speichers noch den Cache genau nach, eine echte Konsole kann langsamer sein. Die Demos liegen nicht in diesem Repository.

**Musik:** `midiOut`, `midiStream` und der MCI-Sequencer (`.mid`-Dateien) spielen auf bis zu 24 Stimmen des Soundchips. Die Klänge
berechnet QRX OS nach dem Start selbst (rund 500 KB Soundspeicher), sie klingen einfacher als aufgenommene
Instrumente. Im Terminal spielt `play DATEI.mid`, `play stop` hält an. Der Code steht in `kernel/midi.c`.

## Rennspiele aus der Zeit von 8 bis 16 MB

Stand 25.12.2026, Demos für Windows, Bild über DirectDraw. Geprüft in Flycast. Wo nichts anderes steht, mit 16 MB.
Flüssig spielbar ist im Rennen keines.

| Spiel (Demo) | Ergebnis | Tempo in der 3D-Szene |
|---|---|---|
| Ignition (`--paged`) | Vorspann, Menüs, Auto- und Streckenwahl, Rennen | 1,2 bis 1,6 Bilder/s, kurz nach dem Start 0,5; Menüs 5 bis 8 |
| Road Rash (`--paged`) | Titel, Menü, Rennen mit Musik. Ohne `--paged` Absturz, weil der Speicher voll ist | 3,5 bis 4,8 Bilder/s |
| Daytona USA | Vorführfahrt, Menüs, Wahl von Strecke und Getriebe, Start des Rennens. Tasten etwas länger halten | Vorführfahrt 5,2 bis 8,1 Bilder/s (mit `-soft` 2,3 bis 3), Rennen am Start 4 bis 5, Menüs 11 bis 20 |
| Sega Rally Championship | Vorführfahrt und Titelbild. Danach Absturz vor dem Hauptmenü, weil die 16 MB voll sind; mit 32 MB (nur im Emulator) laufen die Menüs bis zum Start des Rennens | Waldfahrt etwa 1,9 Bilder/s (ohne die GPU 0,7 bis 0,8), Wagen in Nahaufnahme 3,8, Vorspann bis 12 |
| Manx TT SuperBike (`--paged`) | Vorführfahrt, ein eigenes Rennen wurde nicht erreicht | 1,9 bis 2,5 Bilder/s |
| Moto Racer (`--paged`) | mit 16 MB nur der Vorspann, dann ist der Speicher voll. Mit 32 MB Rennen | 1,5 bis 2 Bilder/s mit 32 MB |
| CART Precision Racing (`--paged`) | mit 16 MB Menü ohne Hintergrund, mit 32 MB vollständige Menüs. Kein Rennen | – |
| Monster Truck Madness 1 und 2 | Menü, teils ohne Hintergrund oder ganz schwarz. Kein Rennen | – |
| Ultim@te Race Pro | läuft nicht: Speicher voll | – |
| POD, Hot Wheels Crash, Official F1 Racing, Mobil 1 Rally | laufen nicht: CD-Treiber, Bildmodus, Registrierung, bleibt stehen | – |

Diese Spiele rechnen ihr Bild selbst, Pixel für Pixel. Bei Daytona USA (Demo vom Oktober 1996) und Sega Rally
Championship (Demo) zeichnet stattdessen die PowerVR2: `qrx-win32` erkennt das Programm an seinem Code, sammelt dessen Vierecke
(bis etwa 900 je Bild, 640 × 400 oder 640 × 480), lässt sie in den
Texturspeicher zeichnen und kopiert das Ergebnis in das Bild des Spiels, das darüber die Anzeigen malt. Den Himmel zeichnet
SH-4-Code (nur bei Daytona). `qrx-win32 -soft` schaltet das ab. Andere Fassungen der Spiele zeichnen weiter selbst. Auf einer echten Konsole ist das
nicht gemessen; vor allem das Zurücklesen aus dem Texturspeicher kann dort anders schnell sein als im Emulator.
Der Code steht in `runtimes/gpugame_dc.c` und `kernel/qflat.c`.

## 3D-Spiele: Direct3D, OpenGL, Glide

Stand 25.12.2026, Demos mit 3D-Ausgabe über die PowerVR2, gemessen mit Protokollausgabe (`-v`).

| Spiel (Demo) | Schnittstelle | Ergebnis | Tempo |
|---|---|---|---|
| Tomb Raider II | Direct3D | Einrichtung, dann der erste Abschnitt mit Lara | 11 bis 19 Bilder/s |
| GLQuake (`-nojoy -nosound -minmemory`) | OpenGL | Demolauf im Spiel | 2 bis 5,5 Bilder/s |
| GLQuake mit der MiniGL von 3dfx (dazu `+gl_max_size 64`) | Glide | Demolauf im Spiel | 0,2 bis 4 Bilder/s |
| Need for Speed II SE (`--paged`) | Glide | mit 16 MB nur das Titelbild, beim Laden der Strecke ist der Speicher voll. Mit 32 MB (umgebaute Konsole, im Emulator nachgestellt) fährt das Rennen, die Autos sind fast schwarz | etwa 1,4 Bilder/s mit 32 MB |
| Hellbender (`--paged`) | – | Menü und Ladebild, dann ist der Speicher voll | – |
| Turok (3dfx- und Direct3D-Ausgabe) | – | Titelbild und Menü; legt beim Start `TEXTURES.DAT` an, dafür reicht die RAM-Disk nicht | – |
| Shadows of the Empire | – | nur das Startfenster, der neue Spieler wird nicht übernommen | – |
| Rogue Squadron, Quake II | – | laufen nicht: Speicher voll | – |

`qrx-win32 --paged` nimmt den Speicher seitenweise statt am Stück. Das ist langsamer, aber jede freie Seite ist nutzbar.
Wird der Speicher dann knapp, packt die Laufzeit Seiten, die das Programm länger nicht benutzt hat (LZ77), und entpackt sie beim
nächsten Zugriff. Dasselbe geschieht bei Programmen, die nicht am Stück in den Speicher passen.
`qrx-win32` meldet eine CPU ohne MMX und SSE. Beides funktioniert, läuft aber nur im Interpreter; ohne die Meldung nehmen Spiele
ihren normalen x86-Code, den der JIT übersetzt. Verlangt ein Programm MMX, hilft `--mmx`.
Die Dreamcast hat keine Gammatabelle. Der 3D-Treiber hellt deshalb Texturen und Farben selbst auf: Tomb Raider II mit 1,8,
GLQuake mit 1,5, andere Programme über die Umgebungsvariable `QRX_GAMMA` und bei Glide über `grGammaCorrectionValue`.
Dateien, die ein Programm neben sich auf die Disc schreiben will, liegen in der RAM-Disk und sind nach dem Ausschalten weg.

## Windows-Anwendungen

| Programm | Ergebnis |
|---|---|
| Editor, Rechner, WineMine, Solitär, Spider (ReactOS/Wine, auf der Disc) | laufen |
| Uhr (auf der Disc) | läuft |
| 7-Zip 9.20, Kommandozeile | zeigt den Inhalt eines Archivs |
| 7-Zip 9.20, Dateimanager | läuft nicht: ImageList_GetImageCount fehlt |
| PuTTYgen 0.60 | Fenster kommt, höher als der Bildschirm; Schlüsselerzeugung nicht geprüft |
| PuTTY 0.60 | Einstellungsfenster erscheint nicht |
| Metapad 3.6 | läuft nicht: braucht riched20.dll |
| SumatraPDF 0.9.4 | beendet sich gleich wieder |

## Amiga-Programme von amiga-news.de, Seiten 1 bis 6

Stand 24.12.2026. 88 Programme mit frei ladbarem 68k-Archiv: **56 laufen**, 8 nur teilweise, 24 nicht.
Ein Klick auf den Namen zeigt das Bildschirmfoto.

### Läuft

| Programm | Beobachtung |
|---|---|
| [7zip](amiga-news/7zip.jpg) | Kommandozeile, startet und zeigt die Version |
| [AmiCloser](amiga-news/AmiCloser.jpg) | Kommandozeile, fragt seine Argumente ab |
| [AmiDevIDE](amiga-news/AmiDevIDE.jpg) | MUI-Oberfläche |
| [AmiMAIL](amiga-news/AmiMAIL.jpg) | MUI, Kontoeinrichtung; Verbindungen brauchen AmiSSL |
| [AmiNUT](amiga-news/AmiNUT.jpg) | läuft, ohne Server im Test |
| [AmiPCEngine](amiga-news/AmiPCEngine.jpg) | Oberfläche; mit Spiel nicht geprüft |
| [AmiSnip](amiga-news/AmiSnip.jpg) | Einstellungen |
| [AmiVCS](amiga-news/AmiVCS.jpg) | Oberfläche und Rückfrage |
| [AnotherWorld](amiga-news/AnotherWorld.jpg) | Einstellungen; das Spiel selbst verlangt 24 MB |
| [Atlantis](amiga-news/Atlantis.jpg) | Animation, 23 Bilder/s |
| [Blitz31](amiga-news/Blitz31.jpg) | spielbar |
| [ChessAI](amiga-news/ChessAI.jpg) | Brett und Figuren |
| [Chezy](amiga-news/Chezy.jpg) | spielbar |
| [CrylicEdit](amiga-news/CrylicEdit.jpg) | Editor |
| [CrylicShow](amiga-news/CrylicShow.jpg) | Fenster ohne Bild geöffnet |
| [DiffMaster](amiga-news/DiffMaster.jpg) | Oberfläche |
| [DruidFire](amiga-news/DruidFire.jpg) | Oberfläche, größer als der Bildschirm |
| [EVO](amiga-news/EVO.jpg) | Compiler startet, ohne Quelltext im Test |
| [Eddy](amiga-news/Eddy.jpg) | Editor |
| [EnvInfo](amiga-news/EnvInfo.jpg) | Kommandozeile |
| [Flashcards](amiga-news/Flashcards.jpg) | Startfenster |
| [Gad123](amiga-news/Gad123.jpg) | Oberfläche |
| [GameBoyRTG](amiga-news/GameBoyRTG.jpg) | Oberfläche; mit Spiel nicht geprüft |
| [Grafx2](amiga-news/Grafx2.jpg) | Malprogramm, etwa 60 s Startzeit |
| [Hangar](amiga-news/Hangar.jpg) | Oberfläche; kein Netz im Test |
| [Kickdown](amiga-news/Kickdown.jpg) | mdtohtml wandelt Markdown um |
| [LayView](amiga-news/LayView.jpg) | Oberfläche |
| [LittleFile](amiga-news/LittleFile.jpg) | Dateimanager |
| [LumiAMP](amiga-news/LumiAMP.jpg) | Oberfläche; Wiedergabe nicht geprüft |
| [LumiDTPrefs](amiga-news/LumiDTPrefs.jpg) | Einstellungen, etwa 45 s Startzeit |
| [LumiFTP](amiga-news/LumiFTP.jpg) | Oberfläche, etwa 80 s Startzeit; Verbindung nicht geprüft |
| [LumiSMB](amiga-news/LumiSMB.jpg) | Oberfläche; Server nicht geprüft |
| [MarkdownPrefs](amiga-news/MarkdownPrefs.jpg) | Einstellungen |
| [MasterGearRTG](amiga-news/MasterGearRTG.jpg) | Oberfläche; mit Spiel nicht geprüft |
| [NFSPrefs](amiga-news/NFSPrefs.jpg) | Oberfläche; der NFS-Handler fehlt |
| [Notes](amiga-news/Notes.jpg) | Notizen (GadTools) |
| [Rubik](amiga-news/Rubik.jpg) | Animation, 25 Bilder/s |
| [SkinPrefs](amiga-news/SkinPrefs.jpg) | Einstellungen |
| [Snakes](amiga-news/Snakes.jpg) | spielbar |
| [StoneBench](amiga-news/StoneBench.jpg) | Oberfläche |
| [ToDo](amiga-news/ToDo.jpg) | Oberfläche |
| [TrasfondoPrefs](amiga-news/TrasfondoPrefs.jpg) | Einstellungen |
| [VDTerminal](amiga-news/VDTerminal.jpg) | Zeichensatz und Farben |
| [Velox](amiga-news/Velox.jpg) | Browser mit Startseite; Netz nicht geprüft |
| [amibench](amiga-news/amibench.jpg) | Messung läuft |
| [cabextract](amiga-news/cabextract.jpg) | Kommandozeile |
| [devtest](amiga-news/devtest.jpg) | Kommandozeile |
| [iGame](amiga-news/iGame.jpg) | MUI-Oberfläche |
| [mruby](amiga-news/mruby.jpg) | führt ein Skript aus |
| [nsfplayer](amiga-news/nsfplayer.jpg) | Oberfläche; Wiedergabe nicht geprüft |
| [nvman](amiga-news/nvman.jpg) | Kommandozeile |
| [oybED](amiga-news/oybED.jpg) | Editor |
| [rjget](amiga-news/rjget.jpg) | Kommandozeile; Download nicht geprüft |
| [saddle](amiga-news/saddle.jpg) | Animation, 10 Bilder/s, nur eine Farbe |
| [untangle](amiga-news/untangle.jpg) | spielbar |
| [NotesMUI](amiga-news/NotesMUI.jpg) | Notizen (MUI) |

### Teilweise

| Programm | Beobachtung |
|---|---|
| [IIe060](amiga-news/IIe060.jpg) | Fenster kommt, Beschriftungen überlappen |
| [PolarClock](amiga-news/PolarClock.jpg) | Fenster kommt, bleibt schwarz |
| [RetroFixManager](amiga-news/RetroFixManager.jpg) | Fenster kommt, bleibt leer |
| [SysMon](amiga-news/SysMon.jpg) | Fenster kommt, Liste und Knöpfe überlappen |
| [UAEClock](amiga-news/UAEClock.jpg) | startet, im Bild ist keine Uhr zu sehen |
| [WBWinCloser](amiga-news/WBWinCloser.jpg) | läuft unsichtbar im Hintergrund, Wirkung nicht geprüft |
| [WhatsAmi](amiga-news/WhatsAmi.jpg) | Fenster kommt, dann fehlt AmiSSL |
| [Xtracker2](amiga-news/Xtracker2.jpg) | Bildschirm öffnet, bleibt schwarz |

### Läuft nicht

| Programm | Beobachtung |
|---|---|
| [ATcadMAX](amiga-news/ATcadMAX.jpg) | Archiv unvollständig heruntergeladen |
| [AmiQuake](amiga-news/AmiQuake.jpg) | verlangt 16 MB Speicher |
| [Amigram](amiga-news/Amigram.jpg) | beendet sich nach dem Start |
| [Bruce](amiga-news/Bruce.jpg) | greift direkt auf Copper und Blitter zu |
| [DangerousDave](amiga-news/DangerousDave.jpg) | greift direkt auf Copper und Blitter zu |
| [DukeNukum1](amiga-news/DukeNukum1.jpg) | greift direkt auf Copper und Blitter zu |
| [FAmiga](amiga-news/FAmiga.jpg) | greift direkt auf Copper und Blitter zu |
| [FindPlus](amiga-news/FindPlus.jpg) | findet seinen Bildschirm nicht (layout.gadget unvollständig) |
| [G3Ed](amiga-news/G3Ed.jpg) | verlangt installierte Bitmap-Schriften |
| [Image2PDF](amiga-news/Image2PDF.jpg) | graphics.hwl lässt sich nicht laden (InternalLoadSeg fehlt) |
| [LumiGram](amiga-news/LumiGram.jpg) | verlangt 16 MB Speicher |
| [LumiSnap](amiga-news/LumiSnap.jpg) | braucht AmiSSL |
| [Oasis](amiga-news/Oasis.jpg) | Speicherzugriff daneben (bus fault) |
| [OpenDUNE](amiga-news/OpenDUNE.jpg) | braucht die Originaldaten von Dune II |
| [OpenSSL](amiga-news/OpenSSL.jpg) | braucht AmiSSL |
| [ProTracker](amiga-news/ProTracker.jpg) | greift direkt auf Copper und Blitter zu |
| [RushHourBelow](amiga-news/RushHourBelow.jpg) | greift direkt auf Copper und Blitter zu |
| [SNDHPaula](amiga-news/SNDHPaula.jpg) | findet die Systemschrift nicht |
| [Sacked](amiga-news/Sacked.jpg) | 6 MB am Stück, im Test nur 4 MB zugeteilt |
| [Solitude](amiga-news/Solitude.jpg) | lädt seine Kartenbilder nicht |
| [Timebomb](amiga-news/Timebomb.jpg) | greift direkt auf Copper und Blitter zu |
| [WidowsCrypt](amiga-news/WidowsCrypt.jpg) | greift direkt auf Copper und Blitter zu |
| [geowars](amiga-news/geowars.jpg) | greift direkt auf Copper und Blitter zu |
| [tilda](amiga-news/tilda.jpg) | die Spieldaten fehlen im Archiv |

### Nicht geprüft

- **Nicht ladbar** (Seite verlangt ein Konto oder lässt automatische Abrufe nicht zu, etwa itch.io und GitHub): OroCadeDemo,
  Papio-Office, DeckCraft, GridCraft, Directory Opus 4.20, MCAmiga, Epsilon's Tools, WarpPNG, Bloody Rocks, Sandtrix.
- **Keine eigenständigen Programme** oder Treiber und Systemteile: colorfield, drawingdt, wmfdt, LumiPNG, ltx-ccon, IconClip.
- **Nicht ausgeführt:** arcomage-aga, operation-backstab.
