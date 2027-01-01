"""English and German texts. (c) 2026 Pascal Papara. GPL v3.

The English text is the key: tr("Ready"). Starts in the language of the
system, German or else English.
"""

from __future__ import annotations

import os
import re
import subprocess
import sys

NAMES = {"en": "English", "de": "Deutsch"}
current = "en"

GERMAN = {
    # Neo Geo
    "Neo Geo CD and cartridges on the Dreamcast": "Neo Geo CD und Module auf der Dreamcast",
    "An emulator with a recompiler, for discs of the Neo Geo CD and for cartridges, with pictures by the PowerVR and the music of the discs. It needs no BIOS. "
    "Put one game or a folder full of them on the disc: with several there is a menu. Or make a disc without a game and swap it for a CD of the Neo Geo. "
    "Cartridges with a chip for protection do not run. Games themselves do not come along.":
        "Ein Emulator mit Recompiler für Discs des Neo Geo CD und für Module, mit Bild vom PowerVR und der Musik der Discs. Er braucht kein BIOS. "
        "Bring ein Spiel oder einen ganzen Ordner auf die Disc: Bei mehreren gibt es ein Menü. Oder erstelle eine Disc ohne Spiel und tausche "
        "sie gegen eine CD des Neo Geo. Module mit Schutzchip laufen nicht. Spiele sind nicht dabei.",
    "Folder with your games: .neo, .zip or ROM sets, and CUE, CCD or ISO of discs":
        "Ordner mit deinen Spielen: .neo, .zip oder ROM-Sätze und CUE, CCD oder ISO von Discs",
    "No game: open the lid and put in a CD of the Neo Geo": "Ohne Spiel: Deckel öffnen und eine CD des Neo Geo einlegen",
    "Neo Geo CD: {}, {} music tracks": "Neo Geo CD: {}, {} Musikspuren",
    "Neo Geo cartridge: {}, graphics {} instead of {} MB": "Neo-Geo-Modul: {}, Grafik {} statt {} MB",
    "No game of the Neo Geo was found here. It can be a .neo file, a ZIP file or folder with the ROMs of a cartridge, or a CUE, CCD or ISO file of a disc.":
        "Hier wurde kein Spiel für das Neo Geo gefunden. Möglich sind eine .neo-Datei, eine ZIP-Datei oder ein Ordner mit den ROMs eines Moduls "
        "oder eine CUE-, CCD- oder ISO-Datei einer Disc.",
    "its cartridge has a chip for protection that this emulator does not know": "sein Modul hat einen Schutzchip, den dieser Emulator nicht kennt",
    "its program is encrypted or not for the Neo Geo": "sein Programm ist verschlüsselt oder nicht für das Neo Geo",
    "parts are missing": "Teile fehlen",
    "{} is left out: {}.": "{} bleibt weg: {}.",
    "{}: there is no room for its music on this disc.": "{}: Für seine Musik ist auf dieser Disc kein Platz.",
    # Atari Jaguar
    "Homebrew and CDs for the Jaguar on the Dreamcast": "Homebrew und CDs für den Jaguar auf der Dreamcast",
    "An emulator for modules, programs and Jaguar CDs, with recompilers for all three processors. It needs no BIOS and no other "
    "program of Atari. Several on one disc begin with a menu, and CDs can be changed while a game runs. Many small programs reach full "
    "speed, large 3D scenes do not. Games themselves do not come along.":
        "Ein Emulator für Module, Programme und CDs des Jaguar, mit Recompilern für alle drei Prozessoren. Er braucht kein BIOS und auch "
        "sonst kein Programm von Atari. Mehrere auf einer Disc beginnen mit einem Menü, und CDs lassen sich im laufenden Spiel wechseln. "
        "Viele kleine Programme erreichen volles Tempo, große 3D-Szenen nicht. Spiele sind nicht dabei.",
    "Folder with your files for the Jaguar: .j64, .jag, .rom, .bin, .cof, .abs, .zip, CDs as .cue or .cdi":
        "Ordner mit deinen Dateien für den Jaguar: .j64, .jag, .rom, .bin, .cof, .abs, .zip, CDs als .cue oder .cdi",
    "Nothing for the Jaguar was found here. It can be a file ending in J64, JAG, ROM, BIN, COF or ABS, a CD as CUE or CDI, a ZIP file, or a folder with such files.":
        "Hier wurde nichts für den Jaguar gefunden. Möglich sind Dateien mit der Endung J64, JAG, ROM, BIN, COF oder ABS, eine CD als CUE oder CDI, eine ZIP-Datei oder ein Ordner damit.",
    "Jaguar CD: {}": "Jaguar-CD: {}",
    "Jaguar program: {}": "Jaguar-Programm: {}",
    "{} has no second session. An image of a Jaguar CD must be CUE with sessions, or CDI.":
        "{} hat keine zweite Sitzung. Das Image einer Jaguar-CD muss CUE mit Sitzungen oder CDI sein.",
    "{} is not the image of a Jaguar CD.": "{} ist kein Image einer Jaguar-CD.",
    # 3DO
    "Homebrew, demos and your own discs of the 3DO": "Homebrew, Demos und deine eigenen Discs für das 3DO",
    "An emulator with recompilers for the processor and the sound chip. It needs no BIOS and no firmware. Put one disc or a folder full "
    "of them on the disc: with several there is a menu, and games of more than one disc are changed there or by opening the lid. Many games "
    "keep full speed, heavy ones run slower. For non-commercial use only. Games themselves do not come along.":
        "Ein Emulator mit Recompilern für Prozessor und Tonchip. Er braucht kein BIOS und keine Firmware. Bring eine Disc oder einen ganzen "
        "Ordner auf die Disc: Bei mehreren gibt es ein Menü, und bei Spielen mit mehr als einer Disc wechselst du dort oder durch Öffnen des "
        "Deckels. Viele Spiele halten das volle Tempo, schwere laufen langsamer. Nur für nicht kommerzielle Nutzung. Spiele sind nicht dabei.",
    "Folder with your discs of the 3DO: .iso, .bin, .img or .zip": "Ordner mit deinen Discs für das 3DO: .iso, .bin, .img oder .zip",
    "No disc of the 3DO was found here. It can be an ISO, BIN or IMG file, a ZIP file, or a folder with such files.":
        "Hier wurde keine Disc für das 3DO gefunden. Möglich sind ISO-, BIN- oder IMG-Dateien, eine ZIP-Datei oder ein Ordner damit.",
    "The image {} is incomplete.": "Das Image {} ist unvollständig.",
    "3DO game: {}": "3DO-Spiel: {}",
    "This is too large for a CD-R. A GDI image has room for more, or choose fewer games.":
        "Das ist zu groß für eine CD-R. In ein GDI-Image passt mehr, oder wähle weniger Spiele.",
    # GameCube
    "Homebrew for the GameCube on the Dreamcast": "Homebrew für den GameCube auf der Dreamcast",
    "An emulator with a recompiler for the processor; the PowerVR draws and the sound chip of the Dreamcast plays. It needs no BIOS. Put one "
    "program or a folder full of them on the disc: with several there is a menu. It is for small homebrew and demos: the Dreamcast has less "
    "memory and far less power, and games from the shop do not run. Programs themselves do not come along.":
        "Ein Emulator mit Recompiler für den Prozessor; der PowerVR zeichnet und der Soundchip der Dreamcast spielt. Er braucht kein BIOS. Bring "
        "ein Programm oder einen ganzen Ordner auf die Disc: Bei mehreren gibt es ein Menü. Gedacht ist er für kleines Homebrew und Demos: Die "
        "Dreamcast hat weniger Speicher und viel weniger Leistung, Spiele aus dem Laden laufen nicht. Programme sind nicht dabei.",
    "Folder with your programs for the GameCube: .dol, .elf, .zip, .iso or .gcm": "Ordner mit deinen Programmen für den GameCube: .dol, .elf, .zip, .iso oder .gcm",
    "No program for the GameCube was found here. It can be a DOL or ELF file, a ZIP file with one, an image of a disc ending in ISO or GCM, or a folder with such files.":
        "Hier wurde kein Programm für den GameCube gefunden. Möglich sind DOL- und ELF-Dateien, eine ZIP-Datei damit, das Image einer Disc mit der Endung ISO oder GCM oder ein Ordner mit solchen Dateien.",
    "GameCube program: {}, {} files on its SD card": "GameCube-Programm: {}, {} Dateien auf seiner SD-Karte",
    "None of the chosen programs is in the folder.": "Keines der gewählten Programme liegt im Ordner.",
    "The menu has room for {} programs: the others are left out.": "Im Menü ist Platz für {} Programme: Die übrigen bleiben weg.",
    "Only the program itself is taken. If it needs the files beside it, choose its folder.":
        "Nur das Programm selbst kommt auf die Disc. Braucht es die Dateien daneben, wähle seinen Ordner.",
    "There are too many files beside {}. Put the program into a folder of its own.": "Neben {} liegen zu viele Dateien. Leg das Programm in einen eigenen Ordner.",
    "These programs are too large for a CD-R. A GDI image has room for more, or choose fewer.":
        "Diese Programme sind zu groß für eine CD-R. In ein GDI-Image passt mehr, oder wähle weniger.",
    # Nintendon't
    "Homebrew for the N64 on the Dreamcast": "Homebrew für das N64 auf der Dreamcast",
    "An emulator with a recompiler for the processor and pictures by the PowerVR. Put one game or a folder full of them on the disc: "
    "with several there is a menu. Not every game runs, and not every one at full speed: pictures are left out first, then it gets slower. "
    "Games themselves do not come along.":
        "Ein Emulator mit Recompiler für den Prozessor und Bild vom PowerVR. Bring ein Spiel oder einen ganzen Ordner auf die Disc: "
        "Bei mehreren gibt es ein Menü. Nicht jedes Spiel läuft, und nicht jedes mit vollem Tempo: Erst fallen Bilder aus, dann wird es "
        "langsamer. Spiele sind nicht dabei.",
    "Folder with your games for the N64: .z64, .n64, .v64 or .zip": "Ordner mit deinen Spielen für das N64: .z64, .n64, .v64 oder .zip",
    "Games": "Spiele",
    "No game of the N64 was found here. It can be a file ending in Z64, N64 or V64, a ZIP file, or a folder with such files.":
        "Hier wurde kein Spiel für das N64 gefunden. Möglich sind Dateien mit der Endung Z64, N64 oder V64, eine ZIP-Datei oder ein Ordner damit.",
    "None of the chosen games is in the folder.": "Keines der gewählten Spiele liegt im Ordner.",
    "The menu has room for {} games: the others are left out.": "Im Menü ist Platz für {} Spiele: Die übrigen bleiben weg.",
    "Reading {}": "Lese {}",
    "N64 game: {}": "N64-Spiel: {}",
    "These games are too large for a CD-R. A GDI image has room for more, or choose fewer.":
        "Diese Spiele sind zu groß für eine CD-R. In ein GDI-Image passt mehr, oder wähle weniger.",
    "make a disc with the emulator {} in this folder; GAMEDATA is a ROM or a folder with ROMs":
        "Disc mit dem Emulator {} in diesem Ordner erstellen; GAMEDATA ist ein ROM oder ein Ordner mit ROMs",
    # PC Engine CD
    "CDs and HuCards of the PC Engine and TurboGrafx-16": "CDs und HuCards der PC Engine und des TurboGrafx-16",
    "An emulator with a recompiler, for CD-ROM², Super CD-ROM², Arcade Card, HuCards and the SuperGrafx. It needs no BIOS and no System Card. "
    "Put one game or many on a disc: with several there is a menu, and the CD can be swapped while the game runs. "
    "Or make a disc without a game and swap it for a CD of the PC Engine. With saved states. Games themselves do not come along.":
        "Ein Emulator mit Recompiler für CD-ROM², Super CD-ROM², Arcade Card, HuCards und SuperGrafx. Er braucht weder BIOS noch System Card. "
        "Bring ein Spiel oder viele auf eine Disc: Bei mehreren gibt es ein Menü, und die CD lässt sich im laufenden Spiel wechseln. "
        "Oder erstelle eine Disc ohne Spiel und tausche sie gegen eine CD der PC Engine. Mit Spielständen an jeder Stelle. Spiele sind nicht dabei.",
    "Folder with your games: CDs as CUE, CCD or ISO, HuCards as .pce, .sgx or .zip": "Ordner mit deinen Spielen: CDs als CUE, CCD oder ISO, HuCards als .pce, .sgx oder .zip",
    "No game: open the lid and put in a CD of the PC Engine": "Ohne Spiel: Deckel öffnen und eine CD der PC Engine einlegen",
    "{} is not the image of a PC Engine disc.": "{} ist kein Image einer CD der PC Engine.",
    "No game of the PC Engine was found here. It can be the image of a CD (CUE with BIN, CCD with IMG, or an ISO file), a HuCard ending in PCE or SGX, a ZIP file, or a folder with such files.":
        "Hier wurde kein Spiel der PC Engine gefunden. Möglich sind das Image einer CD (CUE mit BIN, CCD mit IMG oder eine ISO-Datei), eine HuCard mit der Endung PCE oder SGX, eine ZIP-Datei oder ein Ordner mit solchen Dateien.",
    "{} is left out: a disc has room for 99 tracks.": "{} bleibt weg: Auf eine Disc passen 99 Spuren.",
    "CD: {}, music tracks: {}": "CD: {}, Musikspuren: {}",
    "HuCard: {}": "HuCard: {}",
    # Mega Drive
    "Cartridges and discs of three consoles on the Dreamcast": "Module und Discs dreier Konsolen auf der Dreamcast",
    "An emulator for cartridges of the Mega Drive and the 32X and for discs of the Mega CD and the CD 32X, with recompilers for all four "
    "processors. It needs no BIOS. Put one game or a folder full of them on the disc: with several there is a menu, and discs can be changed "
    "while playing. 32X games run with less power for their processors than on the console. Games themselves do not come along.":
        "Ein Emulator für Module des Mega Drive und des 32X und für Discs des Mega CD und des CD 32X, mit Recompilern für alle vier "
        "Prozessoren. Er braucht kein BIOS. Bring ein Spiel oder einen ganzen Ordner auf die Disc: Bei mehreren gibt es ein Menü, und Discs "
        "lassen sich im Spiel wechseln. 32X-Spiele laufen mit weniger Rechenzeit als auf der Konsole. Spiele selbst sind nicht dabei.",
    "Folder with your games: .md, .gen, .bin, .smd, .32x, .zip, or discs as .cue, .ccd, .iso":
        "Ordner mit deinen Spielen: .md, .gen, .bin, .smd, .32x, .zip oder Discs als .cue, .ccd, .iso",
    "{} is not the image of a Mega CD disc.": "{} ist kein Image einer Mega-CD-Disc.",
    "No game of Mega Drive, Mega CD or 32X was found here. It can be a file ending in MD, GEN, BIN, SMD or 32X, a ZIP file, the image of a disc as CUE, CCD or ISO, or a folder with such files.":
        "Hier wurde kein Spiel für Mega Drive, Mega CD oder 32X gefunden. Möglich sind Dateien mit der Endung MD, GEN, BIN, SMD oder 32X, eine ZIP-Datei, das Image einer Disc als CUE, CCD oder ISO oder ein Ordner damit.",
    "These discs have more than 95 tracks of music together. Choose fewer.": "Diese Discs haben zusammen mehr als 95 Musikspuren. Wähle weniger.",
    "{} game: {}": "{}-Spiel: {}",
    "These games are too large for a CD-R. A GDI image has room for more, or choose fewer.":
        "Diese Spiele sind zu groß für einen CD-Rohling. In ein GDI-Image passt mehr, oder wähle weniger.",
    # Amiga CD32
    "Amiga CDs and freeware on the Dreamcast": "Amiga-CDs und Freeware auf der Dreamcast",
    "An emulator with a recompiler for the processor and a free system in place of the Kickstart: no ROM of Commodore is needed. "
    "Put images of your own CD32 discs on the disc, games and demos for the Amiga 1200 as they are on Aminet, or WHDLoad installs, up to 999 of them. "
    "You can change the CD while a program runs, also for a real one, and save its state until you switch off. Not every program runs.":
        "Ein Emulator mit Recompiler für den Prozessor und einem freien System anstelle des Kickstarts: Ein ROM von Commodore ist nicht nötig. "
        "Bring Images deiner eigenen CD32-Discs mit, Spiele und Demos für den Amiga 1200, so wie sie im Aminet liegen, oder Installationen für WHDLoad, bis zu 999 Stück. "
        "Die CD lässt sich im laufenden Programm wechseln, auch gegen eine echte, und sein Stand sichern, bis du ausschaltest. Nicht jedes Programm läuft.",
    "Folder with CD images (CUE, CCD, ISO), archives (.lha, .zip) or an Amiga program":
        "Ordner mit CD-Images (CUE, CCD, ISO), Archiven (.lha, .zip) oder einem Amiga-Programm",
    "CDs": "CDs",
    "No image: open the lid and put in a CD of the CD32": "Ohne Image: Deckel öffnen und eine CD des CD32 einlegen",
    "There is no CD image and no Amiga program in {}.": "In {} ist kein CD-Image und kein Amiga-Programm.",
    "{} is not the image of a CD for the Amiga.": "{} ist kein Image einer CD für den Amiga.",
    "{}: there is no Amiga program in it.": "{}: Darin ist kein Amiga-Programm.",
    "This is no slave of WHDLoad.": "Das ist kein Slave von WHDLoad.",
    "{} needs a Kickstart of Commodore ({}). Nothing free takes its place.": "{} braucht ein Kickstart von Commodore ({}). Dafür gibt es keinen freien Ersatz.",
    "WHDLoad by Bert Jahn starts this. It is free for private use and comes from {}": "Das startet WHDLoad von Bert Jahn. Es ist für private Zwecke frei und kommt von {}",
    "WHDLoad could not be downloaded: {}. Put {} beside your files.": "WHDLoad ließ sich nicht herunterladen: {}. Lege {} neben deine Dateien.",
    "This is too much for one disc. Take fewer titles.": "Das ist zu viel für eine Disc. Nimm weniger Titel.",
    "At most {} CDs fit in the list.": "Höchstens {} CDs passen in die Liste.",
    "Reading the CDs for the Amiga": "Lese die CDs für den Amiga",
    "CD: {}": "CD: {}",
    "None of this can be started.": "Nichts davon lässt sich starten.",
    "These CDs have {} pieces of music together, a disc has room for 90.": "Diese CDs haben zusammen {} Musikstücke, auf eine Disc passen 90.",
    "This is too much for a CD-R. A GDI image has room for it.": "Das ist zu viel für eine CD-R. In ein GDI-Image passt es.",
    "make a disc with the {} emulator in this folder; GAMEDATA is a CD image, an archive with an Amiga program or a folder with "
    "several, without it the console asks for a CD":
        "Disc mit dem {}-Emulator in diesem Ordner erstellen; GAMEDATA ist ein CD-Image, ein Archiv mit einem Amiga-Programm oder ein Ordner "
        "mit mehreren, ohne es fragt die Konsole nach einer CD",
    # Sega Saturn
    "Your Saturn discs on the Dreamcast": "Deine Saturn-Discs auf der Dreamcast",
    "An emulator with a recompiler for both processors, pictures by the PowerVR with filters, saved states and three layouts for "
    "the buttons. It needs no BIOS. Put the image of your own Saturn disc on the disc, or make a disc without a game and swap it "
    "for a CD of the Saturn. Not every game runs, and large 3D games run slower than on the Saturn.":
        "Ein Emulator mit Recompiler für beide Prozessoren, Bild vom PowerVR mit Filtern, Spielständen an jeder Stelle und drei "
        "Tastenbelegungen. Er braucht kein BIOS. Bring das Image deiner eigenen Saturn-Disc mit, oder erstelle eine Disc ohne Spiel "
        "und tausche sie gegen eine CD des Saturn. Nicht jedes Spiel läuft, und große 3D-Spiele laufen langsamer als auf dem Saturn.",
    "Image of your Saturn disc: CUE with BIN, CCD with IMG, or ISO": "Image deiner Saturn-Disc: CUE mit BIN, CCD mit IMG oder ISO",
    "No game: open the lid and put in a CD of the Saturn": "Ohne Spiel: Deckel öffnen und eine CD des Saturn einlegen",
    "Use my own disc image": "Eigenes Disc-Image verwenden",
    "Disc images": "Disc-Images",
    "{} is missing, it belongs to {}.": "{} fehlt, die Datei gehört zu {}.",
    "{} is not music in CD quality.": "{} ist keine Musik in CD-Qualität.",
    "{}: this kind of file is not known: {}": "{}: Diese Art von Datei ist nicht bekannt: {}",
    "{}: this kind of track is not known: {}": "{}: Diese Art von Track ist nicht bekannt: {}",
    "{} cannot be read.": "{} lässt sich nicht lesen.",
    "{} is not the image of a Saturn disc.": "{} ist kein Image einer Saturn-Disc.",
    "{} is incomplete.": "{} ist unvollständig.",
    "No image of a Saturn disc was found here. It can be CUE with BIN, CCD with IMG, or an ISO file.":
        "Hier wurde kein Image einer Saturn-Disc gefunden. Möglich sind CUE mit BIN, CCD mit IMG oder eine ISO-Datei.",
    "Reading the Saturn disc": "Lese die Saturn-Disc",
    "Saturn disc: {}": "Saturn-Disc: {}",
    "Music tracks: {}": "Musikspuren: {}",
    "This image has no music tracks. If the game should have music, choose the CUE or CCD file with all files beside it.":
        "Dieses Image hat keine Musikspuren. Soll das Spiel Musik haben, wähle die CUE- oder CCD-Datei, mit allen Dateien daneben.",
    "This game is too large for a CD-R. A GDI image has room for it.": "Dieses Spiel ist zu groß für eine CD-R. In ein GDI-Image passt es.",
    "make a disc with the {} emulator in this folder; GAMEDATA is the image of a disc, without it the console asks for one":
        "Disc mit dem {}-Emulator in diesem Ordner erstellen; GAMEDATA ist das Image einer Disc, ohne es fragt die Konsole danach",
    # window
    "Buy me a coffee, coke or pizza": "Spendier mir Kaffee, Cola oder Pizza",
    "Open folder": "Ordner öffnen",
    "Details": "Details",
    "Hide details": "Details ausblenden",
    "Disc": "Disc",
    "Download": "Herunterladen",
    "Starting …": "Wird gestartet …",
    "Downloaded. Now choose the missions.": "Heruntergeladen. Wähle jetzt die Missionen.",
    "What do you want to play?": "Was möchtest du spielen?",
    "I have a folder with game data …": "Ich habe einen Ordner mit Spieldaten …",
    "All games": "Alle Spiele",
    "Tested in the Flycast emulator, not on a real Dreamcast.": "Getestet im Emulator Flycast, nicht auf einer echten Dreamcast.",
    "Download the free demo ({})": "Kostenlose Demo herunterladen ({})",
    "Download the free demos ({})": "Kostenlose Demos herunterladen ({})",
    "The demos contain no licence by Electronic Arts, only this note:":
        "Die Demos enthalten keine Lizenz von Electronic Arts, nur diesen Hinweis:",
    "Download the free game ({})": "Kostenloses Spiel herunterladen ({})",
    "From a public archive, checked and never run.": "Aus einem öffentlichen Archiv, geprüft und nie ausgeführt.",
    "Not enough free space: a GDI image takes 1.2 GB. Choose another folder, or only the CDI image.":
        "Zu wenig freier Platz: Ein GDI-Image braucht 1,2 GB. Wähle einen anderen Ordner oder nur das CDI-Image.",
    "Needs {} of free space.": "Braucht {} freien Platz.",
    "Use my own folder": "Eigenen Ordner verwenden",
    "One mission makes one image.": "Eine Mission ergibt ein Image.",
    "Select none for all of them.": "Ohne Auswahl kommen alle auf die Disc.",
    "Maps": "Karten",
    "Levels": "Level",
    "Home page": "Startseite",
    "Leave this empty for the start page with search and bookmarks.": "Leer lassen für die Startseite mit Suche und Lesezeichen.",
    "Programs for the disc": "Programme für die Disc",
    "for emulators and optical drive emulators (GDEMU, MODE)": "für Emulatoren und Laufwerksersatz (GDEMU, MODE)",
    "for burning to a CD-R (80 minutes)": "zum Brennen auf CD-R (80 Minuten)",
    "Separate CD tracks": "Einzelne CD-Tracks",
    "for burning with cdrecord/wodim": "zum Brennen mit cdrecord/wodim",
    # games
    "Games with a free demo": "Spiele mit kostenloser Demo",
    "The creator downloads the demo. With some games your own copy works as well.":
        "Der Creator lädt die Demo herunter. Bei manchen Spielen geht auch deine eigene Kopie.",
    "Free games": "Kostenlose Spiele",
    "Complete games, no game data of others needed.": "Vollständige Spiele, ohne Spieldaten anderer.",
    "Programs": "Programme",
    "Discs for more than playing.": "Discs für mehr als Spielen.",
    "The horror classic by id Software": "Der Horror-Klassiker von id Software",
    "The whole campaign of your own copy, or the first level with the free demo. With real-time light and shadow.":
        "Die ganze Kampagne aus deiner eigenen Kopie oder der Anfang aus der kostenlosen Demo. Mit Licht und Schatten in Echtzeit.",
    "Folder of Doom 3 or of its demo (pak000.pk4 or demo00.pk4)": "Ordner von Doom 3 oder der Demo (pak000.pk4 oder demo00.pk4)",
    "Kyle Katarn against the Empire, for one or two": "Kyle Katarn gegen das Imperium, für einen oder zwei",
    "The level of the free demo with weapons, lightsaber and the Force. One or two players on one screen, together or against each other.":
        "Das Level der kostenlosen Demo mit Waffen, Lichtschwert und der Macht. Ein oder zwei Spieler an einem Bildschirm, miteinander oder gegeneinander.",
    "A student of the Force, for one or two": "Schülerin der Macht, für einen oder zwei",
    "The two levels of the free demo, Tatooine and Corellia. One or two players on one screen, together or against each other.":
        "Die zwei Level der kostenlosen Demo, Tatooine und Corellia. Ein oder zwei Spieler an einem Bildschirm, miteinander oder gegeneinander.",
    "Folder of the demo (assets0.pk3)": "Ordner der Demo (assets0.pk3)",
    "A mission in Normandy, 1944": "Ein Einsatz in der Normandie, 1944",
    "The mission of the free demo: a village behind the front, with the soldiers, scripts and weapons of the original.":
        "Die Mission der kostenlosen Demo: ein Dorf hinter der Front, mit den Soldaten, Skripten und Waffen des Originals.",
    "Folder of the demo (its .pk3 files)": "Ordner der Demo (die .pk3-Dateien)",
    "Split screen for two soldiers": "Geteilter Bildschirm für zwei Soldaten",
    "The maps Malta and Druckkammern of the free demo for several players. Two of you share one screen, "
    "every one for himself, in teams, or in Tug of War. There are no bots, so it needs company.":
        "Die Karten Malta und Druckkammern der kostenlosen Demo für mehrere Spieler. Ihr spielt zu zweit an einem "
        "Bildschirm, jeder gegen jeden, in Teams oder als Tauziehen. Es gibt keine Bots, es braucht also Mitspieler.",
    "Folder of the demo (pak1.pk3)": "Ordner der Demo (pak1.pk3)",
    "Escape from the castle": "Flucht aus der Burg",
    "The first levels of the campaign from the free demo, with film scenes, music and saving to the memory card.":
        "Die ersten Level der Kampagne aus der kostenlosen Demo, mit Filmszenen, Musik und Speichern auf der Memory Card.",
    "Folder of the demo (pak0.pk3)": "Ordner der Demo (pak0.pk3)",
    "Hordes of monsters in Egypt": "Monsterhorden in Ägypten",
    "The levels of the demo, or your own copy of the full game. Save in the middle of a level on the memory card.":
        "Die Level der Demo oder deine eigene Kopie des ganzen Spiels. Speichert mitten im Level auf die Memory Card.",
    "Folder of the game or of its demo (.gro files)": "Ordner des Spiels oder der Demo (.gro-Dateien)",
    "Free flight through tunnels and canyons": "Freier Flug durch Tunnel und Schluchten",
    "The level of the free demo with briefing, map and music, and two arenas for the network game.":
        "Der Level der kostenlosen Demo mit Einsatzbesprechung, Karte und Musik, dazu zwei Arenen für das Netzwerkspiel.",
    "Folder of the demo (d3demo.hog)": "Ordner der Demo (d3demo.hog)",
    "GDI against Nod in first person": "GDI gegen Nod aus der Ich-Perspektive",
    "The map Under of the free demo, with the bases of both sides, vehicles, and bots as team mates and enemies.":
        "Die Karte Under der kostenlosen Demo, mit den Basen beider Seiten, Fahrzeugen und Bots als Mitspieler und Gegner.",
    "Folder of the demo (ALWAYS.DAT)": "Ordner der Demo (ALWAYS.DAT)",
    "A thief in the night": "Ein Dieb in der Nacht",
    "A free stealth game with more than 200 missions. One mission makes one image; you can add missions of your own.":
        "Ein freies Schleichspiel mit mehr als 200 Missionen. Eine Mission ergibt ein Image, eigene lassen sich hinzufügen.",
    "Folder of The Dark Mod (tdm_base01.pk4)": "Ordner von The Dark Mod (tdm_base01.pk4)",
    "Arcade racing in the dullest town in the world": "Arcade-Rennen in der langweiligsten Stadt der Welt",
    "An open island with traffic, rivals, boost and crashes, drawn like a comic. Races, chases and a radio with ten stations.":
        "Eine offene Insel mit Verkehr, Rivalen, Boost und Crashes, gezeichnet wie ein Comic. Rennen, Verfolgungen und ein Radio "
        "mit zehn Sendern.",
    "Road racing by day, dusk and night": "Straßenrennen bei Tag, Dämmerung und Nacht",
    "Three tracks and three cars of its own, a road book with 24 events, traffic, police, and patrols in which you are the police. "
    "Two tracks, a car, sounds, speech and music come along from the free demos of Need for Speed II and III, or more from "
    "your own copy of these or of High Stakes for the PC.":
        "Drei eigene Strecken und drei eigene Autos, ein Road Book mit 24 Prüfungen, Verkehr, Polizei und Streifen, in denen du die "
        "Polizei bist. Zwei Strecken, ein Auto, Klänge, Sprache und Musik kommen aus den kostenlosen Demos von Need for Speed II und "
        "III dazu, oder mehr aus deiner eigenen Kopie davon oder von Brennender Asphalt für den PC.",
    "Street racing through a city at night": "Straßenrennen durch eine Stadt bei Nacht",
    "A city, three cars and a drag strip of its own, twelve nights of circuit, knockout, drift and drag, a garage with paint, vinyls, "
    "body kits, rims, neon and tuning, and two players on one screen. City, cars, sounds and song come along from your own copy of the "
    "PC demo of Need for Speed Underground.":
        "Eine eigene Stadt, drei Autos und eine Drag-Strecke, zwölf Nächte mit Rundkurs, Knockout, Drift und Drag, eine Garage mit Lack, "
        "Folien, Anbauteilen, Felgen, Neon und Tuning, dazu zwei Spieler auf einem Bildschirm. Stadt, Autos, Klänge und Song kommen aus "
        "deiner eigenen PC-Demo von Need for Speed Underground dazu.",
    "Folder with the demo: unpacked, its .exe, a .zip or the parts .001, .002 …":
        "Ordner mit der Demo: entpackt, als .exe, als .zip oder in Teilen .001, .002 …",
    "Converting the city and the cars": "Stadt und Autos werden umgewandelt",
    "No city that {} can read was found here. It reads the PC demo of Need for Speed Underground.":
        "Hier ist keine Stadt, die {} lesen kann. Es liest die PC-Demo von Need for Speed Underground.",
    "Folder with the game or demo, or with its .zip": "Ordner mit dem Spiel oder der Demo oder mit deren .zip",
    "Only what belongs to the game": "Nur was zum Spiel gehört",
    "with {}: only what belongs to the game, no download": "mit {}: nur was zum Spiel gehört, kein Download",
    "Unpacking the archives": "Archive werden entpackt",
    "Converting tracks and cars": "Strecken und Autos werden umgewandelt",
    "This archive is too large: {}": "Dieses Archiv ist zu groß: {}",
    "No tracks or cars that {} can read were found here. It reads those of Need for Speed II, II SE, III and High Stakes for the PC.":
        "Hier sind keine Strecken oder Autos, die {} lesen kann. Es liest die von Need for Speed II, II SE, III und Brennender "
        "Asphalt für den PC.",
    "Rally with jumps, loops and glass pipes": "Rallye mit Sprüngen, Loopings und Glasröhren",
    "18 tracks from the jungle to Mars, five cups and 13 vehicles from the rally car to the hovercraft, with the driving physics "
    "of the free original. You race against the ghosts of its record drives.":
        "18 Strecken vom Dschungel bis zum Mars, fünf Pokale und 13 Fahrzeuge vom Rallyewagen bis zum Schwebegleiter, mit der "
        "Fahrphysik des freien Originals. Du fährst gegen die Geister seiner Rekordfahrten.",
    "A racing simulation for up to four players": "Eine Rennsimulation für bis zu vier Spieler",
    "The Open Racing Car Simulator with 36 tracks and 13 cars. One to four players on one screen, against each other and "
    "against up to seven computer drivers.":
        "The Open Racing Car Simulator mit 36 Strecken und 13 Autos. Ein bis vier Spieler auf einem Bildschirm, gegeneinander und "
        "gegen bis zu sieben Computerfahrer.",
    "From Vietnam into the time of the dinosaurs": "Aus Vietnam in die Zeit der Dinosaurier",
    "A shooter with a story of its own: 1968 a helicopter falls through a rift in time. Prologue and nine chapters. "
    "Contains drastic violence.":
        "Ein Shooter mit eigener Geschichte: 1968 stürzt ein Hubschrauber durch einen Spalt in der Zeit. Vorspiel und neun Kapitel. "
        "Enthält drastische Gewalt.",
    "Web browser": "Webbrowser",
    "Web pages and YouTube on the Dreamcast": "Webseiten und YouTube auf der Dreamcast",
    "NetSurf with an interface for joypad, mouse and keyboard, with JavaScript, films and an ad blocker. "
    "Needs a broadband or LAN adapter.":
        "NetSurf mit Bedienung für Joypad, Maus und Tastatur, mit JavaScript, Filmen und Werbeblocker. "
        "Braucht einen Breitband- oder LAN-Adapter.",
    "A desktop for programs of Windows, AmigaOS and Linux": "Ein Desktop für Programme von Windows, AmigaOS und Linux",
    "Runs many programs for Windows (32 bit, also with DirectX, OpenGL and Glide) and AmigaOS 3.x (68k, also with MUI and ReAction), and simple ones for Linux. "
    "With windows, a start menu, a terminal, sound and network, for joypad, mouse and keyboard. "
    "Put your own programs on the disc: files, folders, .zip or .lha. "
    "DOS, 16-bit Windows and Amiga games that use the chips directly do not run, Windows programs have no network, and 16 MB of memory set a limit.":
        "Startet viele Programme für Windows (32 Bit, auch mit DirectX, OpenGL und Glide) und AmigaOS 3.x (68k, auch mit MUI und ReAction), dazu einfache für Linux. "
        "Mit Fenstern, Startmenü, Terminal, Ton und Netzwerk, für Joypad, Maus und Tastatur. "
        "Lege eigene Programme auf die Disc: Dateien, Ordner, .zip oder .lha. "
        "DOS, 16-Bit-Windows und Amiga-Spiele, die direkt auf die Chips zugreifen, laufen nicht, Windows-Programme haben kein Netzwerk, und 16 MB Speicher setzen eine Grenze.",
    # Medal of Honor
    "Only the free demo of Medal of Honor: Allied Assault works, not the full game.":
        "Es geht nur die kostenlose Demo von Medal of Honor: Allied Assault, nicht das ganze Spiel.",
    # Jedi Knight
    "Only the free demo of {} works, not the full game.": "Es geht nur die kostenlose Demo von {}, nicht das ganze Spiel.",
    "Converting textures and models": "Texturen und Modelle umwandeln",
    "Converting sounds and music": "Klänge und Musik umwandeln",
    # Serious Sam
    "The game data in {} is damaged.": "Die Spieldaten in {} sind beschädigt.",
    "This is Serious Sam: The Second Encounter. Only The First Encounter works.":
        "Das ist Serious Sam: The Second Encounter. Es geht nur The First Encounter.",
    "Converting textures, models and sounds": "Texturen, Modelle und Klänge umwandeln",
    "This does not fit on the disc. Please choose fewer maps.":
        "Das passt nicht auf die Disc. Bitte weniger Karten auswählen.",
    "Game data": "Spieldaten",
    "Output folder": "Zielordner",
    "Choose …": "Auswählen …",
    "Keep intermediate files (makes the next run faster)":
        "Zwischendateien behalten (nächster Lauf geht schneller)",
    "Add mission …": "Mission hinzufügen …",
    "Missions of The Dark Mod": "Missionen für The Dark Mod",
    "Missions": "Missionen",
    "All files": "Alle Dateien",
    "Cancel": "Abbrechen",
    "Ready": "Bereit",
    "Done": "Fertig",
    "Error": "Fehler",
    "Cancelled": "Abgebrochen",
    "Cancelling …": "Wird abgebrochen …",
    "Folder with the game data": "Ordner mit den Spieldaten",
    "Only for you: the image contains game data.": "Nur für dich: Das Image enthält Spieldaten.",
    "Unexpected error: {}": "Unerwarteter Fehler: {}",
    "Please send the file {} from the output folder.": "Bitte schicke die Datei {} aus dem Zielordner.",
    "Cancel the build and quit?": "Erstellung abbrechen und beenden?",
    "Licence of the demo": "Lizenz der Demo",
    "Licence of The Dark Mod": "Lizenz von The Dark Mod",
    "Downloading The Dark Mod": "The Dark Mod herunterladen",
    "The Dark Mod could not be downloaded: {}": "The Dark Mod ließ sich nicht herunterladen: {}",
    "Accept": "Annehmen",
    "Decline": "Ablehnen",
    "Downloading the demo": "Demo herunterladen",
    "Downloading the demo from {}": "Demo wird geladen von {}",
    "Unpacking the demo": "Demo auspacken",
    "the checksum is wrong": "die Prüfsumme stimmt nicht",
    "the connection broke off": "die Verbindung ist abgebrochen",
    "the server sends whole files only": "der Server schickt nur ganze Dateien",
    "The demo could not be downloaded: {}": "Die Demo ließ sich nicht herunterladen: {}",
    "Please choose an output folder and at least one output.": "Bitte Zielordner und mindestens eine Ausgabe wählen.",
    # Serious Sam's demo
    "There is something else in {}. Please choose another folder.":
        "In {} liegt schon etwas anderes. Bitte einen anderen Ordner wählen.",
    # Descent 3
    "{} is missing in this folder.": "{} fehlt in diesem Ordner.",
    "This is not an archive of Descent 3.": "Das ist kein Archiv von Descent 3.",
    "This archive of Descent 3 is damaged.": "Dieses Archiv von Descent 3 ist beschädigt.",
    "Cannot convert {}": "{} lässt sich nicht umwandeln",
    # Return to Castle Wolfenstein
    "This is the full version of Return to Castle Wolfenstein. Only the free demo works.":
        "Das ist die Vollversion von Return to Castle Wolfenstein. Es geht nur die kostenlose Demo.",
    # Quake II and Kingpin
    "Alone against the Strogg": "Allein gegen die Strogg",
    "The three levels of the free demo, which follow each other, also for up to four players. Save in the middle of a level on the memory card.":
        "Die drei Level der kostenlosen Demo, die aufeinander folgen, auch für bis zu vier Spieler. Speichert mitten im Level auf die Memory Card.",
    "Gangs, pipes and pistols, for adults only": "Banden, Rohre und Pistolen, nur für Erwachsene",
    "The levels of the demo in Skidrow: talk, hire people, trade and fight, also with up to four players. "
    "For adults only: brutal violence and very coarse language.":
        "Die Level der Demo in Skidrow: reden, Leute anheuern, handeln und kämpfen, auch mit bis zu vier Spielern. "
        "Nur für Erwachsene: brutale Gewalt und sehr derbe Sprache.",
    "Folder of the demo (pak0.pak)": "Ordner der Demo (pak0.pak)",
    "This is the full version of Quake II. Only the free demo works.":
        "Das ist die Vollversion von Quake II. Es geht nur die kostenlose Demo.",
    "This is the full version of Kingpin. Only the demo works.": "Das ist die Vollversion von Kingpin. Es geht nur die Demo.",
    # Cro-Mag Rally
    "Cavemen race for up to four players": "Steinzeitrennen für bis zu vier Spieler",
    "The complete game by Pangea Software in its free new edition: nine tracks, eight arenas, "
    "split screen for two to four players, tournament and battles.":
        "Das vollständige Spiel von Pangea Software in seiner freien Neuauflage: neun Strecken, acht Arenen, "
        "geteilter Bildschirm für zwei bis vier Spieler, Turnier und Kämpfe.",
    "Folder of Cro-Mag Rally (with the folder Data)": "Ordner von Cro-Mag Rally (mit dem Ordner Data)",
    "Downloading {}": "{} wird heruntergeladen",
    "Downloading the game from {}": "Das Spiel wird von {} heruntergeladen",
    "The game could not be downloaded: {}": "Das Spiel konnte nicht heruntergeladen werden: {}",
    "The game data is damaged: {}": "Die Spieldaten sind beschädigt: {}",
    "This is not the folder of {}: {}": "Das ist nicht der Ordner von {}: {}",
    # Wolfenstein: Enemy Territory
    "Unpacking the game": "Spiel auspacken",
    "Axis against Allies for up to four players": "Achsenmächte gegen Alliierte für bis zu vier Spieler",
    "The free game with its six levels, for one to four players on one screen. There are no bots and no network game, "
    "so it needs company.":
        "Das kostenlose Spiel mit seinen sechs Karten, für einen bis vier Spieler an einem Bildschirm. Es gibt keine Bots "
        "und kein Netzwerkspiel, es braucht also Gesellschaft.",
    "Folder of the game or of its test version (pak0.pk3)": "Ordner des Spiels oder seiner Testversion (pak0.pk3)",
    # Aliens versus Predator
    "Marine, Alien or Predator: all three demos": "Marine, Alien oder Predator: alle drei Demos",
    "The three free demos on one disc: as a Marine with motion tracker and pulse rifle, as an Alien on walls and ceilings, and as a cloaked Predator. "
    "Game by Rebellion. For non-commercial use only. For adults only.":
        "Die drei kostenlosen Demos auf einer Disc: als Marine mit Bewegungsmelder und Pulsgewehr, als Alien an Wänden und Decken und als getarnter Predator. "
        "Spiel von Rebellion. Nur für nicht kommerzielle Nutzung. Nur für Erwachsene.",
    "Folder of one or more of the demos, unpacked or as .zip": "Ordner mit einer oder mehreren der Demos, ausgepackt oder als .zip",
    "This is the full version of Aliens versus Predator. Only the free demos work.":
        "Das ist die Vollversion von Aliens versus Predator. Es gehen nur die kostenlosen Demos.",
    "There is no demo of Aliens versus Predator in this folder.": "In diesem Ordner ist keine Demo von Aliens versus Predator.",
    # Crazy Taxi 3
    "Three crazy minutes in Glitter Oasis": "Drei verrückte Minuten in Glitter Oasis",
    "The way through the PC demo of 2004 with its own data: Angel, the city at night, customers and groups, traffic, dash and drift. "
    "A hobby project, not by Sega. The licence of the demo is strict, the creator shows it before.":
        "Der Ablauf der PC-Demo von 2004 mit ihren eigenen Daten: Angel, die Stadt bei Nacht, Fahrgäste und Gruppen, Verkehr, Dash und Drift. "
        "Ein Hobbyprojekt, nicht von Sega. Die Lizenz der Demo ist streng, der Creator zeigt sie vorher.",
    "Folder with the demo: its installer (.exe) or unpacked": "Ordner mit der Demo: ihr Installer (.exe) oder ausgepackt",
    "There is no demo of Crazy Taxi 3 in this folder.": "In diesem Ordner ist keine Demo von Crazy Taxi 3.",
    "A file of the demo is missing: {}": "Eine Datei der Demo fehlt: {}",
    # Sonic Heroes
    "Three at once through Seaside Hill": "Zu dritt durch Seaside Hill",
    "The level of the PC demo of 2004 with its own data: Sonic, Tails and Knuckles, rings, enemies, loops, rails and the team attack. "
    "With your own full version more levels, teams, films and bosses, not tested yet. "
    "A hobby project, not by Sega, and not the complete game. The licence is strict, the creator shows it before the download.":
        "Das Level der PC-Demo von 2004 mit seinen eigenen Daten: Sonic, Tails und Knuckles, Ringe, Gegner, Loopings, Schienen und der Teamangriff. "
        "Mit deiner Vollversion mehr Level, Teams, Filme und Bossgegner, noch ungetestet. "
        "Ein Hobbyprojekt, nicht von Sega, und nicht das vollständige Spiel. Die Lizenz ist streng, der Creator zeigt sie vor dem Herunterladen.",
    "Folder of the game for the PC (with dvdroot), or with its demo (.zip, .exe)": "Ordner des Spiels für den PC (mit dvdroot) oder mit seiner Demo (.zip, .exe)",
    "There is no Sonic Heroes for the PC in this folder, neither the demo nor the full version.":
        "In diesem Ordner ist kein Sonic Heroes für den PC, weder die Demo noch die Vollversion.",
    "There is no level {} in the game data.": "In den Spieldaten gibt es kein Level {}.",
    "FFmpeg is not on this computer: the disc gets no films.": "FFmpeg ist nicht auf diesem Computer: Die Disc bekommt keine Filme.",
    # PureReality
    "A day in a level of your own Unreal Engine 4 game": "Ein Tag in einem Level deines eigenen Unreal-Engine-4-Spiels",
    "Walk through a level of your own game: talk, work, shop, search drawers, catch crates in time and spar, by day and night. The people, their "
    "texts and the music belong to PureReality; the story and the rules of the game do not come along. Needs a game that is not encrypted, "
    "with the Unreal Engine 4.12 to 4.27, and grown people in it. Many games are encrypted, and not every level fits.":
        "Geh durch ein Level deines eigenen Spiels: reden, arbeiten, einkaufen, Schubladen durchsuchen, Kisten rechtzeitig auffangen und Übungskämpfe, bei Tag und Nacht. "
        "Die Leute, ihre Texte und die Musik gehören zu PureReality; Handlung und Regeln des Spiels kommen nicht mit. Nötig ist ein unverschlüsseltes Spiel "
        "mit der Unreal Engine 4.12 bis 4.27, in dem erwachsene Figuren vorkommen. Viele Spiele sind verschlüsselt, und nicht jedes Level passt.",
    "Folder of a game with the Unreal Engine 4 (its .pak files in it)": "Ordner eines Spiels mit der Unreal Engine 4 (mit seinen .pak-Dateien)",
    "Levels": "Level",
    "Looking for levels and people": "Suche Level und Figuren",
    "Converting the level": "Wandle das Level um",
    "Converting people and their movements": "Wandle Figuren und Bewegungen um",
    "Placing the people": "Verteile die Leute",
    "Level: {}": "Level: {}",
    "There is no level in this game that PureReality can read.": "In diesem Spiel ist kein Level, das PureReality lesen kann.",
    "There is no grown person with movements for standing and walking in this game. PureReality needs one.":
        "In diesem Spiel ist keine erwachsene Figur mit Bewegungen zum Stehen und Gehen. PureReality braucht eine.",
    "There is not enough ground to walk on in this level. Choose another one.": "In diesem Level ist zu wenig Boden zum Gehen. Wähle ein anderes.",
    "This level is too much for the memory of the Dreamcast. Choose another one.": "Dieses Level ist zu groß für den Speicher der Dreamcast. Wähle ein anderes.",
    "This game is encrypted. PureReality does not open encrypted games.": "Dieses Spiel ist verschlüsselt. PureReality öffnet keine verschlüsselten Spiele.",
    "PureReality cannot read this game: {}": "PureReality kann dieses Spiel nicht lesen: {}",
    "There is no game with the Unreal Engine 4 in this folder.": "In diesem Ordner ist kein Spiel mit der Unreal Engine 4.",
    "PureReality puts one level on a disc. Choose one.": "PureReality bringt ein Level auf eine Disc. Wähle eines.",
    "make a disc with a day in a level of your own game in this folder; GAMEDATA is the game, --maps one level":
        "erzeugt eine Disc mit einem Tag in einem Level des eigenen Spiels in diesem Ordner; GAMEDATA ist das Spiel, --maps ein Level",
    # Racer
    "Simulation of a sports car, alone, against others or for two": "Fahrsimulator: allein, gegen andere oder zu zweit",
    "The car simulator by Ruud van Gaal with its original physics: a Renault Alpine A110 on the track Carlswood. Race against three "
    "opponents, against the clock, with two on one screen or with up to four consoles over the network. Other cars and tracks for Racer come along from your folder. "
    "For non-commercial use only.":
        "Der Fahrsimulator von Ruud van Gaal mit seiner Originalphysik: ein Renault Alpine A110 auf der Strecke Carlswood. Fahr gegen "
        "drei Gegner, gegen die Uhr, zu zweit an einem Bildschirm oder mit bis zu vier Konsolen übers Netzwerk. Andere Autos und Strecken für Racer kommen aus deinem "
        "Ordner mit. Nur für nicht kommerzielle Zwecke.",
    "Folder of Racer 0.5 (racer.ini)": "Ordner von Racer 0.5 (racer.ini)",
    "There is no Racer 0.5 in this folder: racer.ini and data/tracks are missing.":
        "In diesem Ordner ist kein Racer 0.5: racer.ini und data/tracks fehlen.",
    "Converting cars and tracks": "Autos und Strecken umwandeln",
    "Racer: {}": "Racer: {}",
    # Speed Dreams
    "Racing simulator with 14 tracks, for up to four players": "Rennsimulator mit 14 Strecken, für bis zu vier Spieler",
    "The free simulator with its original physics, drivers and tracks: nine sports cars, circuits, country roads and ovals. "
    "Races against up to seven opponents, practice, and one to four players on one screen.":
        "Der freie Simulator mit seiner Originalphysik, seinen Fahrern und Strecken: neun Sportwagen, Rundkurse, Landstraßen und "
        "Ovale. Rennen gegen bis zu sieben Gegner, Training und ein bis vier Spieler an einem Bildschirm.",
    "Folder of the source archives of Speed Dreams 2.3.0": "Ordner mit den Quelltext-Archiven von Speed Dreams 2.3.0",
    "There is no Speed Dreams 2.3.0 in this folder: data/tracks, data/cars or data/drivers is missing.":
        "In diesem Ordner ist kein Speed Dreams 2.3.0: data/tracks, data/cars oder data/drivers fehlt.",
    "Speed Dreams: {}": "Speed Dreams: {}",
    # Command & Conquer: Renegade
    "Only the free demo of Renegade for several players works, not another version.":
        "Es geht nur die kostenlose Mehrspieler-Demo von Renegade, keine andere Version.",
    # QRX OS One
    "Programs for the disc. Files, folders and archives (.zip, .lha) go to the folders Windows, Amiga and Linux.":
        "Programme für die Disc. Dateien, Ordner und Archive (.zip, .lha) kommen in die Ordner Windows, Amiga und Linux.",
    "Program": "Programm",
    "Folder": "Ordner",
    "Add files …": "Dateien hinzufügen …",
    "Add folder …": "Ordner hinzufügen …",
    "Remove": "Entfernen",
    "Put into": "Nach",
    "Programs and archives": "Programme und Archive",
    "Folder with a program": "Ordner mit einem Programm",
    "Create disc": "Disc erstellen",
    "Reading the programs": "Programme lesen",
    "Only pass on images with software that you may pass on.":
        "Gib nur Images mit Software weiter, die du weitergeben darfst.",
    "{} has a password.": "{} hat ein Passwort.",
    "{} does not exist.": "{} gibt es nicht.",
    "{} could not be unpacked: {}": "{} ließ sich nicht entpacken: {}",
    "There is no file in {}.": "In {} ist keine Datei.",
    "There is no program for Windows, the Amiga or Linux in {}.":
        "In {} ist kein Programm für Windows, Amiga oder Linux.",
    "{} is {}, QRX OS One does not run it.": "{} ist {}, das startet QRX OS One nicht.",
    "a Windows program for another processor": "ein Windows-Programm für einen anderen Prozessor",
    "a 16-bit Windows program": "ein 16-Bit-Windows-Programm",
    "a DOS program": "ein DOS-Programm",
    "a program for PowerPC": "ein Programm für PowerPC",
    "a Linux program for another processor": "ein Linux-Programm für einen anderen Prozessor",
    "Warning: {}": "Achtung: {}",
    "QRX OS One is not part of this copy of the program.": "QRX OS One ist in dieser Ausgabe des Programms nicht dabei.",
    "The disc could not be made: {}": "Die Disc ließ sich nicht erstellen: {}",
    "program for the folder {} of the QRX disc: file, folder, .zip or .lha, can be repeated":
        "Programm für den Ordner {} der QRX-Disc: Datei, Ordner, .zip oder .lha, mehrfach möglich",
    "program for the QRX disc, the creator finds the system":
        "Programm für die QRX-Disc, das System wird erkannt",
    "commands QRX OS One runs at the start, separated by semicolons":
        "Befehle, die QRX OS One beim Start ausführt, durch Semikolon getrennt",
    # steps
    "Converting textures": "Texturen umwandeln",
    "Converting sounds": "Klänge umwandeln",
    "Converting maps, models and animations": "Karten, Modelle und Animationen umwandeln",
    "Computing the lighting of the maps": "Licht der Karten berechnen",
    "Packing game data": "Spieldaten packen",
    "Compiling game scripts": "Spielskripte übersetzen",
    "Writing {}": "{} schreiben",
    # messages
    "This Doom 3 is without the patch 1.3.1. Please install the patch first.":
        "Diesem Doom 3 fehlt der Patch 1.3.1. Bitte installiere ihn zuerst.",
    "This is the BFG Edition. The original Doom 3 (pak000.pk4 …) or the demo (demo00.pk4) is needed.":
        "Das ist die BFG Edition. Gebraucht wird das ursprüngliche Doom 3 (pak000.pk4 …) oder die Demo (demo00.pk4).",
    "There is no game data in this folder (pak000.pk4, demo00.pk4, tdm_base01.pk4 or .gro files).":
        "In diesem Ordner sind keine Spieldaten (pak000.pk4, demo00.pk4, tdm_base01.pk4 oder .gro-Dateien).",
    "There is no mission in the folder fms of The Dark Mod. Please add one.":
        "Im Ordner fms von The Dark Mod ist keine Mission. Bitte eine hinzufügen.",
    "Missions need the data of The Dark Mod (tdm_base01.pk4).":
        "Missionen brauchen die Daten von The Dark Mod (tdm_base01.pk4).",
    "{} is not a mission of The Dark Mod.": "{} ist keine Mission für The Dark Mod.",
    "Warning:": "Achtung:",
    "Warning: the mission {} has an open area that is too large for the memory of the Dreamcast. "
    "It will probably not start.":
        "Achtung: Die Mission {} hat ein offenes Gebiet, das zu groß für den Speicher des Dreamcast ist. "
        "Sie startet wahrscheinlich nicht.",
    "Warning: {} asks for The Dark Mod {}. The port is based on 2.0, the mission may not work.":
        "Achtung: {} verlangt The Dark Mod {}. Der Port basiert auf 2.0, die Mission läuft vielleicht nicht.",
    "There is no map in the mission {}.": "In der Mission {} ist keine Karte.",
    "The game scripts could not be compiled (code {}):": "Die Spielskripte ließen sich nicht übersetzen (Code {}):",
    "The script function {} is left out: {}": "Die Skriptfunktion {} wird weggelassen: {}",
    "The map {} does not fit on a disc.": "Die Karte {} passt nicht auf eine Disc.",
    "None of the chosen maps is in the data.": "Keine der gewählten Karten ist in den Daten.",
    "Please choose an output folder outside the game data.":
        "Bitte einen Zielordner außerhalb der Spieldaten wählen.",
    "{} textures failed, for example {}": "{} Texturen fehlerhaft, zum Beispiel {}",
    "This is not an address of a web page: {}": "Das ist keine Adresse einer Webseite: {}",
    # command line
    "make a disc with {} in this folder; downloads two demos unless GAMEDATA is a folder with tracks and cars":
        "erstellt in diesem Ordner eine Disc mit {}; lädt zwei Demos, wenn GAMEDATA kein Ordner mit Strecken und Autos ist",
    "make a disc with {} in this folder; downloads the free game unless GAMEDATA is its folder":
        "eine Disc mit {} in diesem Ordner erstellen; lädt das freie Spiel, wenn SPIELDATEN nicht sein Ordner ist",
    "make a disc with {} in this folder, no game data needed": "eine Disc mit {} in diesem Ordner erstellen, ohne Spieldaten",
    "make a disc with the free demo of {} in this folder; downloads the demo unless GAMEDATA is its folder":
        "eine Disc mit der kostenlosen Demo von {} in diesem Ordner erstellen; lädt die Demo, wenn GAMEDATA nicht ihr Ordner ist",
    "home page of the browser": "Startseite des Browsers",
    "folder with pak000.pk4, demo00.pk4, tdm_base01.pk4 or the .gro files of Serious Sam":
        "Ordner mit pak000.pk4, demo00.pk4, tdm_base01.pk4 oder den .gro-Dateien von Serious Sam",
    "output folder": "Zielordner",
    "for emulators and optical drive emulators": "für Emulatoren und Laufwerksersatz",
    "for burning to a CD-R": "zum Brennen auf CD-R",
    "CD tracks for cdrecord/wodim": "CD-Tracks für cdrecord/wodim",
    "only these maps, separated by commas": "nur diese Karten, durch Komma getrennt",
    "file with a mission of The Dark Mod, can be repeated":
        "Datei mit einer Mission für The Dark Mod, mehrfach möglich",
    "download the free Doom 3 demo to this folder": "die kostenlose Doom-3-Demo in diesen Ordner laden",
    "download the free Serious Sam demo to this folder": "die kostenlose Serious-Sam-Demo in diesen Ordner laden",
    "download The Dark Mod 2.0, a free game, to this folder": "das kostenlose Spiel The Dark Mod 2.0 in diesen Ordner laden",
    "accept the licence of the download without asking": "die Lizenz des Downloads ohne Rückfrage annehmen",
    "Accept this licence? (yes/no)": "Diese Lizenz annehmen? (ja/nein)",
    "keep intermediate files": "Zwischendateien behalten",
    "language of the messages": "Sprache der Meldungen",
}

# the converter in tools/d3dc reports in German
CONVERTER = {
    "Kollision und Entities": "collision and entities", "Start in Segment": "start in segment",
    "Engine-Overlay in": "Engine files in", "animierte Modelle": "animated models", "vorkompilierte": "precompiled",
    "Animationen": "animations", "Materialien": "materials", "Kollision": "collision", "Dreiecke": "triangles",
    "Texturen": "textures", "Segmente": "segments", "Segment": "segment", "Modelle": "models", "größtes": "largest",
    "größte": "largest", "Portale": "portals", "Polygone": "polygons", "Skripte": "scripts", "bis": "up to",
    "Klänge": "sounds", "Minuten": "minutes", "werden von der Disc gespielt": "are played from the disc",
    "nicht lesbar": "not readable", "Achtung": "Warning",
    "zu wenig Speicher, es geht mit einem Prozess weiter": "too little memory, going on with one process", "zum Beispiel": "for example",
}
_words = re.compile(r"\b(" + "|".join(sorted(map(re.escape, CONVERTER), key=len, reverse=True)) + r")\b")


def tr(text: str, *values) -> str:
    if current == "de":
        text = GERMAN[text]
    return text.format(*values) if values else text


def converter_line(text: str) -> str:
    return text if current == "de" else _words.sub(lambda m: CONVERTER[m[0]], text)


def use(code: str):
    global current
    if code not in NAMES:
        raise ValueError(code)
    current = code


def system_language() -> str:
    try:
        if sys.platform == "win32":
            import ctypes
            return "de" if ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3FF == 7 else "en"
        if sys.platform == "darwin":        # programs started from the Finder have no LANG
            out = subprocess.run(["defaults", "read", "-g", "AppleLanguages"], capture_output=True, text=True,
                                 timeout=5).stdout
            first = re.search(r"[a-z]{2}", out)
            return "de" if first and first[0] == "de" else "en"
    except (OSError, AttributeError, subprocess.SubprocessError):
        pass
    for name in ("LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"):
        if os.environ.get(name):
            return "de" if os.environ[name].lower().startswith("de") else "en"
    return "en"
