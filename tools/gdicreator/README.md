# Dreamcast Disc Creator

© 2026 Pascal Papara, GPL v3

[English](#english) · [Deutsch](#deutsch)

## English

Makes disc images for the Dreamcast, on Windows, macOS and Linux. Game data is not included.

| Disc | Data |
|---|---|
| Doom 3 | your own copy, or the [free demo](#the-doom-3-demo) |
| [Medal of Honor: Allied Assault](#medal-of-honor-allied-assault), [Medal of Honor: Spearhead](#medal-of-honor-spearhead), [Return to Castle Wolfenstein](#return-to-castle-wolfenstein), [Quake II](#quake-ii), [Kingpin](#kingpin), [Aliens versus Predator](#aliens-versus-predator), [Crazy Taxi 3](#crazy-taxi-3), [Sonic Heroes](#sonic-heroes), [Descent 3](#descent-3), [Command & Conquer: Renegade](#command--conquer-renegade), [Jedi Outcast and Jedi Academy](#jedi-outcast-and-jedi-academy) | the free demo, downloaded by the creator |
| [Wolfenstein: Enemy Territory](#wolfenstein-enemy-territory) | the free game, downloaded by the creator |
| [Serious Sam: The First Encounter](#serious-sam-the-first-encounter) | your own copy, or the free demo |
| [The Dark Mod](#the-dark-mod) | a free game, downloaded by the creator |
| [Cro-Mag Rally](#cro-mag-rally) | a free game, downloaded by the creator |
| [Speed Dreams](#speed-dreams) | a free racing simulator, downloaded by the creator |
| [Racer](#racer) | a free car simulator, downloaded by the creator; your folder of Racer 0.5 adds cars and tracks |
| [Redline Atlas](#redline-atlas) | none needed; two free demos, downloaded by the creator, or your own racing games add tracks, cars and sounds |
| [Sega Saturn](#sega-saturn) | an image of your own Saturn disc, or none, for original Saturn CDs |
| [Neo Geo](#neo-geo) | your games: .neo, ZIP or ROM sets of cartridges, images of discs, or none, for original CDs of the Neo Geo CD |
| [PC Engine CD](#pc-engine-cd) | images of your CDs and HuCards of the PC Engine: one, several, or a folder; or none, for original CDs |
| [Mega Drive, Mega CD and 32X](#mega-drive-mega-cd-and-32x) | your own cartridge ROMs and disc images: one, several, or a folder |
| [Amiga CD32](#amiga-cd32) | games and demos for the Amiga, images of your own CDs, or none, for real CDs |
| [PlayStation](#playstation) | images of your own PlayStation discs or homebrew, one or a folder; or none, for original CDs |
| [Nintendon't](#nintendont) | homebrew ROMs for the N64: one, several, or a folder |
| [PureReality](#purereality) | your own game with the Unreal Engine 4, not encrypted |
| [Atari Jaguar](#atari-jaguar) | homebrew cartridges, programs and CD images for the Jaguar: one, several, or a folder |
| [3DO](#3do) | homebrew, demos and your own discs of the 3DO: one, several, or a folder |
| [Sodium Nights](#sodium-nights) | none needed; your own PC demo of Need for Speed Underground adds city, cars and sounds |
| [TORCS](#torcs), [Dullsville Drift, SPALTZEIT](#dullsville-drift-and-spaltzeit), [Stunt Rally](#stunt-rally), [Web browser](#web-browser), [QRX OS One](#qrx-os-one-with-your-own-programs) | none needed |

1. Start the program (`Doom3DC-Creator`). It uses the language of your system;
   switch it at the top right, or on the command line with `--lang en` or `de`.
2. Choose a game. Its page says what it needs: **Download** fetches the free data after you
   have accepted the licence, **Use my own folder** takes data you have. With
   "I have a folder with game data …" on the first page the program finds out by itself which game it is.
   Doom 3 needs `Doom 3/base` of the full version (with patch 1.3.1) or `demo` of the demo;
   the BFG Edition does not work.
3. Choose the output folder and formats, then "Create disc". Most demos take a minute or two,
   the one of Doom 3 a good three minutes on four cores, the full version much longer.

| Output | Use |
|---|---|
| GDI | Emulators (Flycast, Redream) and optical drive emulators (GDEMU, MODE). Cannot be burned. |
| CDI | Burning to an 80 minute CD-R, on Windows with DiscJuggler or ImgBurn (with the CDI plugin) |
| CD tracks | Burning with `cdrecord`/`wodim` (Linux, macOS) |

If not everything fits on one disc, you get several (`…_Disc1`, `…_Disc2`).
"New Game" then starts the first map of that disc.

To burn the tracks, without ejecting the CD in between:

```sh
wodim dev=/dev/sr0 speed=8 -multi -audio Doom3_audio.raw
wodim dev=/dev/sr0 speed=8 -multi -xa Doom3_data.iso
```

**Which consoles boot CD-Rs?** Most of them. Units built from about November
2000 on lack the necessary MIL-CD support.

**Warning at the first start:** The program is not signed. Windows: "More
info", "Run anyway". macOS: System Settings, Privacy & Security, "Open Anyway".

**Sharing:** Images with data of a game are only for yourself.

### The Doom 3 demo

id Software published the demo for free in 2004. The creator downloads the unchanged
installer for Linux (version 1.1.1286, 485 MB) to your computer, checks its SHA-256,
shows the licence in it and unpacks the data after you have accepted it. It works
the same on Windows and macOS, nothing in the installer is run. Sources, in this order:

- [GWDG](https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/doom3/linux/), a mirror of id Software's former FTP server
- [Internet Archive](https://archive.org/details/doom3-linux-1.1.1286-demo.x86)

A download that broke off goes on where it stopped. This project does not contain
or pass on the demo.

```sh
python tools/gdicreator/gdicreator.py --get-demo FOLDER
python tools/gdicreator/gdicreator.py FOLDER OUTPUT --gdi
```

### If something goes wrong

`doom3dc-log.txt` in the output folder says what the program did and which game
files it found. If the game stops on the console, it shows a blue screen: please
send a photo of it. START + down + X + Y held for a second shows it for a
picture that hangs.

### Command line and source code

```sh
pip install -r tools/gdicreator/requirements.txt
python tools/gdicreator/gdicreator.py                      # window
python tools/gdicreator/gdicreator.py DATA OUTPUT --cdi --maps mars_city1,mc_underground
```

`resources/` holds the Dreamcast program and the helper programs. After changes
to the engine, make them again with `make -C dc creator`. The finished programs
are built by `.github/workflows/gdicreator.yml`.

### Descent 3

A disc with [Descent 3](../../docs/DESCENT3.md). The creator downloads the demo for Linux (45 MB) from [Loki's server](https://updates.lokigames.com/loki_demos/) or, if that fails, [dotsrc.org](https://mirrors.dotsrc.org/lokigames/updates/loki_demos/)
to the output folder, checks its SHA-256 and converts it, which takes less than a minute. Nothing in the
installer is run. The images contain data of the game and are only for yourself.

```sh
python tools/gdicreator/gdicreator.py --descent3 OUTPUT --gdi
```

After changes to the engine: `make -C descent3 creator`.

### Serious Sam: The First Encounter

Choose the folder of the game with its `.gro` files, or the folder of the demo; the
program recognises the game by itself. Making the image of the demo takes a few seconds.

No game at hand? The download first shows the licence of Croteam, then downloads the
unchanged demo for Windows (83 MB) from the [Internet Archive](https://archive.org/details/SeriousSamDemo) to your
computer, checks its SHA-256 and unpacks the data. Nothing in it is run, and this project does not contain or
pass on the demo.

```sh
python tools/gdicreator/gdicreator.py --get-sam-demo FOLDER
python tools/gdicreator/gdicreator.py FOLDER/SeriousSamDemo OUTPUT --gdi
```

Tested with the demo in Flycast. The full game and real consoles have not been tested yet,
and large levels may not fit into the memory. The Second Encounter does not work.
The image contains data by Croteam and is only for yourself.
Controls and state: [sam/README.md](../../sam/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py "Serious Sam" OUTPUT --gdi
```

After changes to this game, make its program again with `make -C sam creator`.

### Return to Castle Wolfenstein

The creator downloads the demo for a single player (118 MB) from the [Internet Archive](https://archive.org/details/WolfSPDemo)
or [GWDG](https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/wolf/win32/), a mirror of id Software's
former FTP server, checks its SHA-256, shows the licence in it and goes on after you have accepted it. Nothing
in the installer is run. Converting takes about two minutes.

Up to four players share the screen, or play through a network. The music is new, not that of the original.
Tested in Flycast only, not on a real console. The full version does not work. The images contain data by
id Software and are only for yourself. Controls and state: [rtcw/README.md](../../rtcw/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --rtcw OUTPUT --gdi
```

After changes to the engine: `make -C rtcw creator`.

### Quake II

The creator downloads the demo (39 MB) from [Yamagi](https://deponie.yamagi.org/quake2/idstuff/) or
[GWDG](https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/quake2/), checks its SHA-256, shows the licence in it
and goes on after you have accepted it. Nothing in the installer is run. Converting takes about a minute.

Up to four players share the screen, or play through a network. Next to the disc the creator puts the folder
`Quake2_PC`: the same game for Windows and Linux, which plays together with the console, as do other programs for Quake II in the
levels of the demo. Finding games on the internet needs a [meeting point](../../quake2/online/README.md#english); there is no public
one yet. The demo has no music, so the converter makes three new
pieces of its own. Tested in Flycast only, not on a real console, and the full version does not work. The images contain
data by id Software and are only for yourself. Controls and state:
[quake2/README.md](../../quake2/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --quake2 OUTPUT --gdi
```

### Kingpin

**For adults only:** Kingpin shows brutal violence and has very coarse language. The disc holds a program of its own
that reads the levels, figures, pictures and sounds of the PC demo and rebuilds the game; nothing of the original
program is on it. People may act differently from the original. The creator downloads the demo (110 MB) from the
[Internet Archive](https://archive.org/details/KingpinLifeOfCrime), checks its SHA-256 and shows the licence in it.
Converting takes about two minutes.

Up to four players share the screen, or play through a network, together with PCs: the creator also makes the
folder `Kingpin_PC` with the program for Windows and Linux. The original Kingpin cannot join. The music is new, not that of the original.
Tested in Flycast only, not on a real console. The full version does not work. The images contain data by Xatrix and
Interplay and are only for yourself. Controls and state: [quake2/README.md](../../quake2/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --kingpin OUTPUT --gdi
```

After changes to one of the two: `make -C quake2 creator creator-pc SDL=FOLDER`.

### Aliens versus Predator

The creator downloads the Marine Demo, the Alien Demo and the Predator Demo of 1998 and 1999 (146 MB together) from
[archive.org](https://archive.org/details/AliensVersusPredatorMarineDemo), checks their SHA-256 and puts all three on one disc. The
Predator Demo is read out of the disc of a magazine there, only its own files and not the whole disc. Before that the creator shows the
terms, which you have to accept. Nothing in the archives is run. You can also give a folder with one or more of the demos, unpacked or
as `.zip`. Converting takes seconds.

The game is by Rebellion. Its source code, and so the disc, is for **non-commercial use only**. For adults only. Tested in Flycast
only, not on a real console, and the full version does not work. The images contain data of the demos and are only for yourself.
Controls and state: [avp/README.md](../../avp/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --avp OUTPUT --gdi
python tools/gdicreator/gdicreator.py --avp OUTPUT DEMOS --cdi
```

After changes: `make -C avp creator`.

### Crazy Taxi 3

The creator downloads the free PC demo of 2004 (102 MB) from [archive.org](https://archive.org/details/SEGAPCDemo), checks its SHA-256
and turns its models, pictures, movements, sounds and music into a disc: the city at night, three minutes with Angel. The program on
the disc is written for this project. Nothing of the demo is run, and nothing of it is in the creator. The installer in a folder of
your own or the unpacked demo work as well. Converting takes about a minute.

This is a hobby project, not by Sega. **The licence of the demo is strict**: it forbids passing it on, and also to analyse and adapt it.
Whether you may convert your own copy for yourself depends on the law of your country. The creator says so before the download and
then shows the licence itself, which is in Japanese; you have to accept both. The images contain data of Sega and are only for
yourself. Tested in Flycast only, not on a real console and not with a controller.
Controls and state: [crazytaxi3/README.md](../../crazytaxi3/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --crazytaxi3 OUTPUT --gdi
python tools/gdicreator/gdicreator.py --crazytaxi3 OUTPUT DEMO --cdi
```

After changes: `make -C crazytaxi3/game creator`.

### Sonic Heroes

The creator downloads the PC demo of 2004 (139 MB) from [archive.org](https://archive.org/details/heroes_trial), checks its SHA-256 and turns
its level, figures, movements, pictures, sounds and music into a disc: Sonic, Tails and Knuckles in Seaside Hill. The program on the disc
is written for this project. Nothing of the demo is run, and nothing of it is in the creator. It is a viewer in which one can play the
level through, not the complete game. The downloaded `.zip`, the installer in it or an installed demo in a folder of your own work as
well. Converting takes about a minute.

Your own **full version** works the same way: choose the folder with `dvdroot` in it, and the levels if you do not want all. Other teams,
films and bosses come along; films need FFmpeg on your computer. This has **not been tested** with a full version yet.

This is a hobby project, not by Sega. **The licence of the game is strict**: it forbids passing it on, and also to take it apart and
adapt it. Whether you may convert your own copy for yourself depends on the law of your country. The creator says so before the download
and then shows the licence itself; you have to accept both. The images contain data of Sega and are only for yourself. Tested in Flycast
only, not on a real console. Controls and state: [sonicheroes/README.md](../../sonicheroes/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --sonicheroes OUTPUT --gdi
python tools/gdicreator/gdicreator.py --sonicheroes OUTPUT GAME --cdi
python tools/gdicreator/gdicreator.py GAME OUTPUT --maps s01,s02 --gdi
```

After changes: `make -C sonicheroes/viewer creator`.

### PureReality

Makes a disc from a level of **your own game with the Unreal Engine 4**: its place, figures and movements, and in it a day by PureReality
with work, a shop, drawers to search, keys to press in time, sparring, day and night. The story and the rules of the game do not come along.
Choose the folder of the game or its `.pak` file and, if you like, one level.

It needs a game that is not encrypted (many are, and the creator does not open those), Unreal Engine 4.12 to 4.27, and a grown person with
movements for standing and walking. A large level takes one to three minutes and needs about 2 GB of memory. The images contain data of
your game and are only for yourself. Tested in Flycast only, not on a real console.
Controls and limits: [purereality/README.md](../../purereality/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py GAME --purereality OUTPUT --gdi
python tools/gdicreator/gdicreator.py GAME --purereality OUTPUT --maps LEVEL --cdi
```

After changes: `make -C purereality/dc creator`.

### Wolfenstein: Enemy Territory

The free game with a **split screen for up to four players** on one console. The creator downloads version 2.60b (276 MB)
from Splash Damage, checks its SHA-256, shows the licence in it and goes on after you have accepted it. Nothing in the
installer is run. Converting takes one to two minutes. No direct download of the PC demo of 2003 was found; a folder
with it should work too, but is not tested.

There are no bots and no network game, so it needs at least two players. With several players it is slow: about 7 to 11
frames per second with two, 4 to 8 with three or four in Flycast. Not tested on a real console. The images contain data by
id Software and Splash Damage and are only for yourself. Controls and state: [et/README.md](../../et/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --et OUTPUT --gdi
```

After changes to the engine: `make -C et creator`.

### Medal of Honor: Allied Assault

The creator downloads the demo for a single player (186 MB) from the [Internet Archive](https://archive.org/details/ea-mohaa-sp-demo),
checks its SHA-256, shows the terms in it and goes on after you have accepted them. Nothing in the installer
is run. Converting takes about a minute. Voices and music are new: a demo downloaded by an older
version lacks them, so the creator downloads it once more.

You play the mission of the demo. Save and load in the pause menu, on a memory card with about 150 free blocks (near the end of the mission a save can be too large for the card);
after a defeat it goes on at the last checkpoint. Subtitles can be switched off. Tested in Flycast only, not on a real console. The full version does not work.
The images contain data by Electronic Arts and are only for yourself. Controls and state:
[mohaa/README.md](../../mohaa/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --mohaa OUTPUT --gdi
```

After changes to the engine: `make -C mohaa creator`.

### Medal of Honor: Spearhead

The two maps of the free demo for several players, Malta and Druckkammern, with **split screen for two players**
at one console: every one for himself, in teams, or in Tug of War on Druckkammern. There are no bots and there is no
network game. The demo lies on the CD of a magazine in the
[Internet Archive](https://archive.org/details/PC_Gamer_Issue_118_January_2003_Disc_1); the creator downloads only its
installer (149 MB), checks its SHA-256 and shows the terms in the demo before. Nothing in the installer is run. Converting
takes about a minute.

Tested in Flycast only, not on a real console: about 30 pictures per second, with a few late ones on
Druckkammern. The full version does not work. The images contain data by Electronic Arts and are only for yourself.
Controls and state: [mohaa/README.md](../../mohaa/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --spearhead OUTPUT --gdi
```

### Jedi Outcast and Jedi Academy

Two discs, each from the free demo for a single player: Star Wars Jedi Knight II: Jedi Outcast (70 MB, one level) and
Star Wars Jedi Knight: Jedi Academy (196 MB, two levels). **New here: split screen for two players**, together or against each other.
The creator downloads the demo from the Internet Archive, checks its SHA-256, shows the licence in it and goes on after you have
accepted it. Nothing in the installer is run. Converting takes one to two minutes.

The licence of the Jedi Outcast demo does not allow changing it or making works derived from it. Read it before you accept it, and
keep the images to yourself: they contain data by LucasArts and Raven Software.

Tested in Flycast only, not on a real console. Mostly about 30 frames per second: alone 46 in Jedi Outcast and 28 to 38 in Jedi Academy (23 where there is much to see), with two players 23 to 29, but only 17 to 18 outside on Tatooine. Save in the pause menu: three places on a memory card in port A1, for which a card has room for three saves of Jedi Academy (about 52 blocks each) or two of Jedi Outcast (about 88).
The full versions do not work. Controls and state: [jediknight/README.md](../../jediknight/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --jk2 OUTPUT --gdi
python tools/gdicreator/gdicreator.py --ja OUTPUT --gdi
```

After changes to the engine: `make -C jediknight creator GAME=jk2` (or `ja`).

### Cro-Mag Rally

The complete racing game by Pangea Software in the free new edition by Iliyas Jorio, with nine tracks, eight arenas and
split screen for up to four players, one controller each. The creator downloads it (144 MB) after you have accepted the
licence. It is under CC BY-NC-SA 4.0: you may pass discs on under the same terms, but not sell them. Tested in Flycast only.
It runs at an even 60 frames per second there; with four players about half of the 17 tracks and arenas change to an even 30 for part or all of the race. More: [cromag/README.md](../../cromag/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --cromag OUTPUT --gdi
```

After changes: `make -C cromag creator`.

### Redline Atlas

A racing game made for this project, complete with three tracks and three cars of its own, a road book with 24 events,
traffic and police. The creator adds two tracks, the Corvette, a police car, dials, sounds, speech and a song from the free PC demos of
Need for Speed III and Need for Speed II SE. It downloads them from the Internet Archive (24 MB, [III](https://archive.org/details/need-for-speed-demo-coll-windows),
[II SE](https://archive.org/details/NFS2SEA)), checks their SHA-256, shows the note of the maker in them and goes on after you have accepted it. Nothing in them is run.
"Only what belongs to the game" (`--without-demos`) leaves them out.

Or give it a folder or .zip with Need for Speed II, II SE, III or High Stakes for the PC, and their tracks, horizons, cars, sounds, music,
speech, pictures and films come along (films need FFmpeg on your computer). Keep all such discs to yourself. The import was tested with these
two demos; films, moving objects and High Stakes only with test files of our own; the disc in Flycast only. More: [redline/README.md](../../redline/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --redline OUTPUT --gdi
python tools/gdicreator/gdicreator.py --redline OUTPUT --gdi --without-demos
python tools/gdicreator/gdicreator.py FOLDER_OR_ZIP --redline OUTPUT --gdi
```

After changes: `make -C redline creator`.

### Sega Saturn

An emulator that starts a game of the Sega Saturn on the Dreamcast, without a BIOS. Give it an image of your own disc: CUE with BIN or WAV,
CCD with IMG, or a single ISO, BIN or IMG file. Music tracks stay music tracks; choose the CUE or CCD for that, a BIN alone knows of no
music (when the sheet lies beside it, the creator uses it). Keep such discs to yourself.

**Without a game** the creator makes a disc that asks for an original Saturn CD: open the lid, change the disc, close the lid.
Whether the drive of a real Dreamcast goes along with it is **not tested**; an emulator can only show the course of it.

Not every game will work, and heavy scenes run slower than on a Saturn: the README of the emulator lists what was tried and how fast it was,
in Flycast only. More: [saturn/README.md](../../saturn/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py GAME.cue --saturn OUTPUT --gdi
python tools/gdicreator/gdicreator.py --saturn OUTPUT --cdi
```

After changes: `make -C saturn creator`.

### Neo Geo

An emulator for discs of the Neo Geo CD and for cartridges (AES and MVS), without a BIOS. Give it one game or a folder: `.neo` files, ZIP files or
folders with the ROMs of a cartridge (`p1`, `s1`, `m1`, `v1`, `c1`, `c2` …), and CUE, CCD or ISO images of discs. With several games there is a menu.
The music of discs comes along as CD tracks. **Without a game** the creator makes a disc that asks for an original CD of the Neo Geo CD.
Cartridges with a chip for protection do not run. Only pass on discs with games that you may pass on.
Tested in Flycast only; what was tried and how fast it was: [neogeo/README.md](../../neogeo/README.md) (German).

```
python tools/gdicreator/gdicreator.py FOLDER_OR_GAME --neogeo OUTPUT --gdi --cdi
python tools/gdicreator/gdicreator.py --neogeo OUTPUT --cdi
```

After changes: `make -C neogeo creator`.

### PC Engine CD

An emulator for the PC Engine and the TurboGrafx-16 with their CD units, **without a BIOS and without a System Card**. It takes CDs (CUE with BIN
or WAV, CCD with IMG, or a single ISO, BIN or IMG file) and HuCards (`.pce`, `.sgx`, also inside `.zip`). Give it one file or a folder with any number of
both: with more than one game the disc starts with a list, and in the creator you choose which ones go onto the disc. Music tracks stay music tracks of
the Dreamcast disc. All CDs together can have 94 of them.

**Swapping CDs:** the menu (L + R + Start) puts another CD of the disc into the unit while the game runs, for games on two CDs.

**Without a game** the creator makes a disc that asks for an original CD of the PC Engine: open the lid, change the disc, close the lid.
Whether the drive of a real Dreamcast goes along with it is **not tested**.

What was tried and how fast it was, in Flycast only, is in [pcecd/README.md](../../pcecd/README.md) (German).
Only pass on discs with games you may pass on.

```sh
python tools/gdicreator/gdicreator.py GAME.cue --pcecd OUTPUT --gdi
python tools/gdicreator/gdicreator.py FOLDER --pcecd OUTPUT --cdi
python tools/gdicreator/gdicreator.py --pcecd OUTPUT --cdi
```

After changes: `make -C pcecd creator`.

### Mega Drive, Mega CD and 32X

An emulator for cartridges of the Mega Drive and the 32X and for discs of the Mega CD (Sega CD) and the CD 32X, without a BIOS or firmware of
the consoles. Give it one game or a folder with as many as you like: `.md`, `.gen`, `.bin`, `.smd`, `.32x`, also in ZIP files, and discs as
CUE with BIN or WAV, CCD with IMG, or ISO. With more than one game the disc starts with a list. Music tracks stay music tracks; choose the CUE
or CCD for that.

**Changing discs:** L + R + Start opens the menu, "Change the disc" lists the other discs on your Dreamcast disc. The game notices an open lid and
then the new disc, as on the console. Put all discs of a game into one folder.

**Saved states:** "Save the state" and "Load the state" in the same menu, three places for each game, for all four systems. They stay until you
switch off or start another game. Small ones, which most Mega Drive games have, also go to the memory card.

Mega Drive games run at full speed with very few exceptions. For the **32X** the Dreamcast is not strong enough for everything: it shows fewer
pictures, and then the two SH-2 get less to do than on the console. What was tried and how fast it was, in Flycast only and never on a real
console, is in [megadrive/README.md](../../megadrive/README.md) (German). Only pass on discs with games that you may pass on.

```sh
python tools/gdicreator/gdicreator.py FOLDER_OR_GAME --megadrive OUTPUT --gdi --cdi
python tools/gdicreator/gdicreator.py FOLDER --megadrive OUTPUT --cdi --maps "MD/Title 1,CD/Title 2"
```

After changes: `make -C megadrive creator`.

### Amiga CD32

An emulator for the Amiga CD32 on the Dreamcast. **No Kickstart and no firmware are needed**: the free system AROS takes their place, with nothing
by Commodore in it. Give it a folder, or a single file, with

- images of your own CDs for the CD32: CUE with BIN or WAV, CCD with IMG, or a single ISO, BIN or IMG file. Music tracks stay music tracks
- games and demos for the Amiga 1200 as they are on [Aminet](https://aminet.net): `.lha` or `.zip`, or an unpacked folder. The creator makes a CD that starts of each
- installs for [WHDLoad](https://www.whdload.de), packed or not: the creator fetches WHDLoad from its site, or takes a `WHDLoad_usr.lha` beside them. Installs that ask for a
  Kickstart ROM are left out, and it says so

Up to 999 of them go on a disc as long as there is room, and a list lets you choose. From 14 titles on it is in alphabetical order, and L and R jump from letter to letter. **You can change the CD while a program runs:** L + R + Start, "Change the disc". The CD
in the drive is on that list too: open the lid, put in a CD of the CD32, close the lid. Whether the drive of a real Dreamcast goes along with it is
**not tested**. Without any image the creator makes a disc that only asks for such a CD.

Games save to the VMU. The menu also saves the state of a running program at any point and brings it back; it lasts until the Dreamcast is switched off.
Controller, mouse and keyboard work. When the creator starts the wrong program of an archive, a file `CD32.INI` beside it says
which one to take:

```ini
[Galaxians.lha]
start = Galaxians/Galaxians
pad = joystick
```

`title`, `workbench` (yes), `pad` (cd32, joystick, mouse), `tv` (pal, ntsc) and `memory` (2, 4, 6, 8) are the other keys, all of them optional.

Tested in Flycast only, with software that may be passed on freely, and with no game that was sold: the README of the emulator lists what was tried and how
fast it was. Not every program runs. Keep discs with bought games to yourself. More: [cd32/README.md](../../cd32/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py FOLDER --cd32 OUTPUT --gdi
python tools/gdicreator/gdicreator.py --cd32 OUTPUT --cdi
```

After changes: `make -C cd32 creator`.

### PlayStation

An emulator that starts discs and homebrew of the first PlayStation on the Dreamcast, without a BIOS of Sony: OpenBIOS comes along. Give it one
disc (CUE with BIN, CCD with IMG, ISO), one program (PS-X EXE) or a folder with many of them. With several there is a list at the start.
Music tracks stay music tracks when the CUE or CCD is chosen. Keep images of bought games to yourself.

**Change of the disc:** L + R + START opens the menu. "Change the disc" opens the lid of the emulated PlayStation and puts in another disc
of the same image, for games with several discs. **Without a game** the creator makes a disc that asks for an original PlayStation CD: open
the lid, change the disc, close the lid. The change within an image was tested in Flycast, the way with an original CD could **not be tested**.

Not every game runs, and not every one at full speed. What was tried and how fast it was, in Flycast only:
[playstation/README.md](../../playstation/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py DISC_OR_FOLDER --playstation OUTPUT --gdi
python tools/gdicreator/gdicreator.py DISC_OR_FOLDER --playstation OUTPUT --gdi --maps "TITLE 1,TITLE 2"
python tools/gdicreator/gdicreator.py --playstation OUTPUT --cdi
```

After changes: `make -C playstation creator`.

### Nintendon't

An emulator for homebrew of the N64, without a BIOS. Give it a ROM (`.z64`, `.n64`, `.v64`), a ZIP or a folder with them. With more than one ROM
the disc starts with a list. In the creator you choose which ones go onto the disc.

Many small programs reach full speed, larger ones with 3D or their own programs for the signal processor do not. What was measured, in Flycast only,
is in [nintendont/README.md](../../nintendont/README.md) (German). Only pass on discs with ROMs that you may pass on.

```sh
python tools/gdicreator/gdicreator.py FOLDER_OR_ROM --nintendont OUTPUT --gdi --cdi
python tools/gdicreator/gdicreator.py FOLDER --nintendont OUTPUT --cdi --maps "Title 1,Title 2"
```

After changes: `make -C nintendont creator`.

### Atari Jaguar

An emulator for homebrew of the Atari Jaguar and Jaguar CD, without a BIOS. Give it a cartridge or program (`.j64`, `.jag`, `.rom`, `.bin`, `.cof`,
`.abs`), a ZIP with them, an image of a CD (`.cue` with `REM SESSION`, or `.cdi`), or a folder. With more than one the disc starts with a list, and
CDs can be swapped: in the menu (L + R + Start) or by opening the lid and putting in another disc.
The same menu saves and loads states of the game, one per game: in the memory, and on the memory card when they are small enough.

Many programs reach full speed, others do not. What was measured, in Flycast only, is in [jaguar/README.md](../../jaguar/README.md) (German).
Only pass on discs with games that you may pass on.

```sh
python tools/gdicreator/gdicreator.py FOLDER_OR_FILE --jaguar OUTPUT --gdi --cdi
python tools/gdicreator/gdicreator.py FOLDER --jaguar OUTPUT --cdi --maps "Title 1,Title 2"
```

After changes: `make -C jaguar creator`.

### 3DO

An emulator for the 3DO, without a BIOS or firmware of the console: discs start with the free opera-boot. Give it an image (`.iso`, `.bin`, `.img`, `.cue`),
a ZIP or a folder with them. With more than one image the disc starts with a list. The disc can be changed in the menu (L + R + Start) or through the lid; a game of several discs was not at hand to try it.
The menu also saves and loads the state of a game, until the console is switched off.

The games tried keep full speed, the heavy ones with fewer pictures. What was tried and how fast it was, in Flycast only, is in [threedo/README.md](../../threedo/README.md) (German). The emulator is **for non-commercial use only**.
Only pass on discs with games that you may pass on.

```sh
python tools/gdicreator/gdicreator.py FOLDER_OR_IMAGE --threedo OUTPUT --gdi --cdi
python tools/gdicreator/gdicreator.py FOLDER --threedo OUTPUT --gdi --maps "Title 1,Title 2"
```

After changes: `make -C threedo creator`.

### Sodium Nights

A street racing game made for this project: a city at night with a circuit and a drag strip, three cars, twelve nights of racing, a garage
with parts and tuning, and two players on one screen. If you have the PC demo of Need for Speed Underground, give the creator its folder:
unpacked, the `.exe` as it was distributed, a .zip or the parts `.001`, `.002` … Then its city, cars, parts, vinyls, rims, traffic, sounds
and song come along; that takes one to two minutes. The creator downloads nothing for this game, and nothing in the demo is run. Keep such a
disc to yourself. The import was tested with one demo, the disc in Flycast only. More: [sodium/README.md](../../sodium/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --sodium OUTPUT --gdi
python tools/gdicreator/gdicreator.py FOLDER_WITH_THE_DEMO --sodium OUTPUT --gdi
```

After changes: `make -C sodium creator`.

### TORCS

The Open Racing Car Simulator 1.3.7 with 36 tracks and 13 cars, for one to four players on one screen and up to eight cars
in all. It needs no data and is finished in a second. Only tracks and cars under the Free Art License are included; the list
of their authors is on the disc ([CREDITS.md](../../torcs/CREDITS.md)). Tested in Flycast only.
More: [torcs/README.md](../../torcs/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --torcs OUTPUT --gdi
```

After changes: `make -C torcs creator`.

### Dullsville Drift and SPALTZEIT

Two games made for this project, a racing game and a shooter. They need no data and are finished in a second.
SPALTZEIT is in English and German; it uses free models of others, the list of their authors is on the disc
([CREDITS.md](../../spaltzeit/CREDITS.md)). Both were tested in Flycast only. More: [dullsville/README.md](../../dullsville/README.md),
[spaltzeit/README.md](../../spaltzeit/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --dullsville OUTPUT --gdi
python tools/gdicreator/gdicreator.py --spaltzeit OUTPUT --gdi
```

After changes: `make -C dullsville creator`, `make -C spaltzeit creator`.

### Stunt Rally

The free rally game by CryHam and others: 18 tracks, 13 vehicles, five cups, with the driving physics of the original. Nothing to
convert, finished in seconds. All authors are in `CREDITS.TXT` on the disc. Tested in Flycast only.
More: [stuntrally/README.md](../../stuntrally/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --stuntrally OUTPUT --gdi
```

After changes: `make -C stuntrally creator`.

### Command & Conquer: Renegade

The creator downloads
the demo for several players (93 MB) from the [Internet Archive](https://archive.org/details/SetupReleasePCGamer),
checks its SHA-256, shows the licence in it and goes on after you have accepted it. Nothing in the installer
is run. Converting takes about a minute.

You play the map "Under" with bots and with vehicles to buy and drive; there is no network game. Tested in Flycast only,
not on a real console. The full version does not work. The images contain data by Electronic Arts and are only
for yourself. Controls and state: [renegade/README.md](../../renegade/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --renegade OUTPUT --gdi
```

After changes to the program: `make -C renegade creator`.

### Racer

The car simulator by Ruud van Gaal with its original physics. The creator shows the licence, downloads car and track (8 MB) from
[racer.nl](http://www.racer.nl) after you have accepted it and checks their SHA-256. With your own folder of Racer 0.5
all cars in `data/cars` and tracks in `data/tracks` come along, many for later versions of Racer too; very large tracks are left out.
It has a split screen for two, replays and a network game for up to four consoles. Tested in Flycast, not on a real console. **For non-commercial use only: neither the program nor the discs may be sold.** Controls and state:
[racer/README.md](../../racer/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --racer OUTPUT --gdi
```

After changes to the program: `make -C racer creator`.

### Speed Dreams

The free racing simulator with its original physics, opponents and tracks: nine sports cars, 14 tracks, up to seven
opponents, and one to four players on one screen. The creator shows the licence, downloads two source archives (950 MB) from
[SourceForge](https://sourceforge.net/projects/speed-dreams/) after you have accepted it and checks their SHA-256. It needs 5.5 GB of
space while it works; converting takes about a minute. With the first archive alone (`…-src-base-…`), unpacked in your own folder,
there is one track. Tested in Flycast only, not on a real console. Controls and state:
[speeddreams/README.md](../../speeddreams/README.md) (German).

```sh
python tools/gdicreator/gdicreator.py --speeddreams OUTPUT --gdi
```

After changes to the program: `make -C speeddreams creator`.

### Web browser

A disc with a web browser (NetSurf with JavaScript). It needs no game data. The console
needs a broadband or LAN adapter; the modem is not supported. The browser starts
in English, its menu switches to German. Settings, bookmarks and logins (cookies)
stay on the memory card, not encrypted. YouTube has a search and a player of its
own (144p). It is untested with real videos over the network: if one does not play,
hold Y while the console starts to check whether your connection gets the addresses.

```sh
python tools/gdicreator/gdicreator.py --browser OUTPUT --gdi --homepage example.com
```

The browser does not check whether certificates have expired. After changes in
`browser/`: `browser/build.sh && browser/creator.sh`. More in
[docs/BROWSER.md](../../docs/BROWSER.md).

### QRX OS One with your own programs

A disc with [QRX OS One for Dreamcast](../../qrxos/README.md),
a desktop that runs programs for Windows (32 bit), the Amiga (68k) and Linux (i386).
Add your programs there: files, folders or archives (`.zip`, `.lha`, `.exe` files
that are zip archives). The creator looks at them and puts them into `Windows`,
`Amiga` or `Linux` on the disc, each in a folder of its own; "Put into" changes
that. It warns about programs for DOS, 16-bit Windows, 64 bit and PowerPC, which do not run.
Setup programs have no hard disk to install to: install or unpack such software
on a computer first and add the folder. The console has 16 MB of memory, which
limits what runs.

```sh
python tools/gdicreator/gdicreator.py --qrx OUTPUT --gdi --windows doom95.zip --amiga iGame.lha
python tools/gdicreator/gdicreator.py --qrx OUTPUT --cdi --payload FOLDER --startup "Windows/calc.exe"
```

`--payload` finds the system itself. `--startup` starts something with the console.
Images with software of others are for you only, unless its licence allows passing it on.
After changes in `qrxos/`: `make -C qrxos disc && qrxos/tools/creator.sh`.

### The Dark Mod

Choose the folder with `tdm_base01.pk4` instead. The list then shows the
missions from its folder `fms`. **Add mission …** adds more of them: pick the
`.pk4` files, for example from [thedarkmod.com](https://www.thedarkmod.com/missions/).
No game yet? The download (`--get-tdm FOLDER`) fetches
version 2.0, 2.4 GB, from the servers of its own installer after you accept
its licence. If it breaks off, start it again: finished files stay.
The game folder stays as it is. Every selected mission makes an image of its
own, in about five minutes.

```sh
python tools/gdicreator/gdicreator.py DARKMOD OUTPUT --gdi --mission my_mission.pk4
```

The port is based on version 2.0. The program warns about missions that ask for
a newer one; they may not work. All missions of the official list were tried:
[docs/TDM_COMPATIBILITY.md](../../docs/TDM_COMPATIBILITY.md). The data is free of
charge but has its own licences: do not share the images. Details (German): [docs/THE_DARK_MOD.md](../../docs/THE_DARK_MOD.md).
The source code of `resources/tdm` is in the branch `the-dark-mod-dc`; after
changes there: `make -C dc GAME=tdm creator`.

## Deutsch

Erzeugt Disc-Images für die Dreamcast, unter Windows, macOS und Linux. Spieldaten sind nicht enthalten.

| Disc | Daten |
|---|---|
| Doom 3 | dein eigenes Spiel oder die [kostenlose Demo](#die-doom-3-demo) |
| [Medal of Honor: Allied Assault](#medal-of-honor-allied-assault-1), [Medal of Honor: Spearhead](#medal-of-honor-spearhead-1), [Return to Castle Wolfenstein](#return-to-castle-wolfenstein-1), [Quake II](#quake-ii-1), [Kingpin](#kingpin-1), [Aliens versus Predator](#aliens-versus-predator-1), [Crazy Taxi 3](#crazy-taxi-3-1), [Sonic Heroes](#sonic-heroes-1), [Descent 3](#descent-3-1), [Command & Conquer: Renegade](#command--conquer-renegade-1), [Jedi Outcast und Jedi Academy](#jedi-outcast-und-jedi-academy) | die kostenlose Demo, der Creator lädt sie |
| [Wolfenstein: Enemy Territory](#wolfenstein-enemy-territory-1) | das kostenlose Spiel, der Creator lädt es |
| [Serious Sam: The First Encounter](#serious-sam-the-first-encounter-1) | dein eigenes Spiel oder die kostenlose Demo |
| [The Dark Mod](#the-dark-mod-1) | freies Spiel, der Creator lädt es |
| [Cro-Mag Rally](#cro-mag-rally-1) | freies Spiel, der Creator lädt es |
| [Speed Dreams](#speed-dreams-1) | freier Rennsimulator, der Creator lädt ihn |
| [Racer](#racer-1) | kostenloser Fahrsimulator, der Creator lädt ihn; dein Ordner von Racer 0.5 bringt Autos und Strecken dazu |
| [Redline Atlas](#redline-atlas-1) | keine nötig; zwei kostenlose Demos, die der Creator lädt, oder deine Rennspiele bringen Strecken, Autos und Klänge dazu |
| [Sega Saturn](#sega-saturn-1) | das Image deiner eigenen Saturn-Disc oder keine, für originale Saturn-CDs |
| [Neo Geo](#neo-geo-1) | deine Spiele: .neo, ZIP oder ROM-Sätze von Modulen, Images von Discs oder keine, für originale CDs des Neo Geo CD |
| [PC Engine CD](#pc-engine-cd-1) | Images deiner CDs und HuCards der PC Engine: eins, mehrere oder ein Ordner; oder keins, für originale CDs |
| [Mega Drive, Mega CD und 32X](#mega-drive-mega-cd-und-32x) | deine eigenen Modul-ROMs und Disc-Images: eins, mehrere oder ein Ordner |
| [Amiga CD32](#amiga-cd32-1) | Spiele und Demos für den Amiga, Images deiner eigenen CDs oder keine, für echte CDs |
| [PlayStation](#playstation-1) | Images deiner eigenen PlayStation-Discs oder Homebrew, einzeln oder als Ordner; oder keine, für originale CDs |
| [Nintendon't](#nintendont-1) | Homebrew-ROMs für das N64: eine, mehrere oder ein Ordner |
| [PureReality](#purereality-1) | dein eigenes Spiel mit der Unreal Engine 4, unverschlüsselt |
| [Atari Jaguar](#atari-jaguar-1) | Homebrew für den Jaguar: Module, Programme und CD-Images, eines, mehrere oder ein Ordner |
| [3DO](#3do-1) | Homebrew, Demos und deine eigenen Discs für das 3DO: eine, mehrere oder ein Ordner |
| [Sodium Nights](#sodium-nights-1) | keine nötig; deine PC-Demo von Need for Speed Underground bringt Stadt, Autos und Klänge dazu |
| [TORCS](#torcs-1), [Dullsville Drift, SPALTZEIT](#dullsville-drift-und-spaltzeit), [Stunt Rally](#stunt-rally-1), [Webbrowser](#webbrowser), [QRX OS One](../../qrxos/README.md) | keine nötig |

1. Programm starten (`Doom3DC-Creator`). Die Sprache folgt dem System und lässt
   sich oben rechts umschalten, in der Kommandozeile mit `--lang de` oder `en`.
2. Ein Spiel wählen. Seine Seite sagt, was es braucht: Der Download holt die kostenlosen Daten, sobald du
   die Lizenz angenommen hast, **Eigenen Ordner verwenden** nimmt vorhandene. Mit
   „Ich habe einen Ordner mit Spieldaten …“ auf der ersten Seite erkennt das Programm das Spiel selbst.
   Doom 3 braucht `Doom 3/base` der Vollversion (mit Patch 1.3.1) oder `demo` der Demo. Die BFG Edition geht nicht.
3. Zielordner und Ausgabe wählen, dann „Disc erstellen“. Die meisten Demos brauchen ein bis zwei Minuten,
   die von Doom 3 auf vier Kernen gut drei, die Vollversion deutlich länger.

| Ausgabe | Wofür |
|---|---|
| GDI | Emulatoren (Flycast, Redream) und Laufwerksersatz (GDEMU, MODE). Lässt sich nicht brennen. |
| CDI | Brennen auf eine 80-Minuten-CD-R, unter Windows mit DiscJuggler oder ImgBurn (mit CDI-Plugin) |
| CD-Tracks | Brennen mit `cdrecord`/`wodim` (Linux, macOS) |

Passt nicht alles auf eine Disc, entstehen mehrere (`…_Disc1`, `…_Disc2`). „New
Game“ startet dann die erste Karte der jeweiligen Disc.

Tracks brennen, ohne die CD dazwischen auszuwerfen:

```sh
wodim dev=/dev/sr0 speed=8 -multi -audio Doom3_audio.raw
wodim dev=/dev/sr0 speed=8 -multi -xa Doom3_data.iso
```

**Welche Konsolen starten CD-Rs?** Die meisten. Etwa ab November 2000 gebaute
Geräte haben die nötige MIL-CD-Unterstützung nicht mehr.

**Warnung beim ersten Start:** Das Programm ist nicht signiert. Windows:
„Weitere Informationen“, „Trotzdem ausführen“. macOS: Systemeinstellungen,
Datenschutz & Sicherheit, „Dennoch öffnen“.

**Weitergabe:** Images mit Spieldaten sind nur für dich selbst.

### Die Doom-3-Demo

id Software hat die Demo 2004 kostenlos veröffentlicht. Der Creator lädt das unveränderte
Installationsprogramm für Linux (Version 1.1.1286, 485 MB) auf deinen Rechner, prüft die
SHA-256-Summe, zeigt die enthaltene Lizenz und packt die Daten aus, sobald du sie
angenommen hast. Das geht genauso unter Windows und macOS, ausgeführt wird daraus nichts.
Quellen, in dieser Reihenfolge:

- [GWDG](https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/doom3/linux/), ein Spiegel des früheren FTP-Servers von id Software
- [Internet Archive](https://archive.org/details/doom3-linux-1.1.1286-demo.x86)

Ein abgebrochener Download geht an derselben Stelle weiter. Dieses Projekt enthält die
Demo nicht und gibt sie nicht weiter.

```sh
python tools/gdicreator/gdicreator.py --get-demo ORDNER
python tools/gdicreator/gdicreator.py ORDNER ZIEL --gdi
```

### Wenn etwas schiefgeht

In `doom3dc-log.txt` im Zielordner steht, was das Programm getan und welche
Spieldateien es gefunden hat. Bleibt das Spiel auf der Konsole stehen, zeigt es
einen blauen Bildschirm: Bitte ein Foto davon schicken. Hängt nur das Bild,
START + unten + X + Y eine Sekunde halten.

### Kommandozeile und Quelltext

```sh
pip install -r tools/gdicreator/requirements.txt
python tools/gdicreator/gdicreator.py                      # Fenster
python tools/gdicreator/gdicreator.py DATEN ZIEL --cdi --maps mars_city1,mc_underground
```

`resources/` enthält das Dreamcast-Programm und die Hilfsprogramme. Nach
Änderungen an der Engine neu erzeugen: `make -C dc creator`. Die fertigen
Programme baut `.github/workflows/gdicreator.yml`.

### Descent 3

Eine Disc mit
[Descent 3](../../docs/DESCENT3.md). Der Creator lädt die Demo für Linux (45 MB) von
[Lokis Server](https://updates.lokigames.com/loki_demos/), ersatzweise von
[dotsrc.org](https://mirrors.dotsrc.org/lokigames/updates/loki_demos/), in den Zielordner, prüft ihre SHA-256 und wandelt sie in
weniger als einer Minute um. Aus dem Installer wird nichts ausgeführt. Die Images enthalten Daten des Spiels und sind nur für dich.

```sh
python tools/gdicreator/gdicreator.py --descent3 ZIEL --gdi
```

Nach Änderungen an der Engine: `make -C descent3 creator`.

### Serious Sam: The First Encounter

Wähle den Ordner des Spiels mit den `.gro`-Dateien oder den Ordner der Demo. Das Programm
erkennt das Spiel selbst. Das Image der Demo ist in wenigen Sekunden fertig.

Kein Spiel zur Hand? Der Download zeigt zuerst die Lizenz von Croteam, lädt dann die
unveränderte Demo für Windows (83 MB) vom [Internet Archive](https://archive.org/details/SeriousSamDemo) auf deinen
Rechner, prüft ihre SHA-256 und packt die Daten aus. Nichts darin wird ausgeführt, und dieses Projekt enthält die
Demo nicht und gibt sie nicht weiter.

```sh
python tools/gdicreator/gdicreator.py --get-sam-demo ORDNER
python tools/gdicreator/gdicreator.py ORDNER/SeriousSamDemo ZIEL --gdi
```

Getestet mit der Demo in Flycast. Vollversion und echte Konsolen sind noch nicht getestet,
große Level passen womöglich nicht in den Speicher. The Second Encounter geht nicht.
Das Image enthält Daten von Croteam und ist nur für dich selbst.
Steuerung und Stand: [sam/README.md](../../sam/README.md).

```sh
python tools/gdicreator/gdicreator.py "Serious Sam" ZIEL --gdi
```

Nach Änderungen an diesem Spiel sein Programm neu erzeugen: `make -C sam creator`.

### Return to Castle Wolfenstein

Der Creator lädt die Einzelspieler-Demo (118 MB) aus dem [Internet Archive](https://archive.org/details/WolfSPDemo)
oder von der [GWDG](https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/wolf/win32/), einem Spiegel des
früheren FTP-Servers von id Software, prüft ihre SHA-256, zeigt die enthaltene Lizenz und macht weiter, wenn du
zugestimmt hast. Aus dem Installer wird nichts ausgeführt. Das Umwandeln dauert etwa zwei Minuten.

Bis zu vier Spieler teilen sich den Bildschirm oder spielen über das Netz. Die Musik ist neu, nicht die des Originals.
Nur in Flycast getestet, nicht auf einer echten Konsole. Die Vollversion geht nicht. Die Images enthalten Daten
von id Software und sind nur für dich selbst. Steuerung und Stand: [rtcw/README.md](../../rtcw/README.md).

```sh
python tools/gdicreator/gdicreator.py --rtcw ZIEL --gdi
```

Nach Änderungen an der Engine: `make -C rtcw creator`.

### Quake II

Der Creator lädt die Demo (39 MB) von [Yamagi](https://deponie.yamagi.org/quake2/idstuff/) oder der
[GWDG](https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/quake2/), prüft ihre SHA-256, zeigt die enthaltene
Lizenz und macht weiter, wenn du zugestimmt hast. Aus dem Installer wird nichts ausgeführt. Das Umwandeln dauert
etwa eine Minute.

Bis zu vier Spieler teilen sich den Bildschirm oder spielen über das Netz. Neben die Disc legt der Creator
den Ordner `Quake2_PC`: dasselbe Spiel für Windows und Linux, das mit der Konsole zusammen spielt, ebenso wie andere Programme für
Quake II in den Leveln der Demo. Um Spiele im Internet zu finden, braucht es einen
[Treffpunkt](../../quake2/online/README.md); einen öffentlichen gibt es noch nicht. Die Demo hat keine Musik, deshalb berechnet der
Umwandler drei neue Stücke. Nur in Flycast getestet, nicht auf einer echten Konsole. Die Vollversion geht nicht. Die Images enthalten Daten von id Software und sind nur für dich selbst. Steuerung und Stand:
[quake2/README.md](../../quake2/README.md).

```sh
python tools/gdicreator/gdicreator.py --quake2 ZIEL --gdi
```

### Kingpin

**Nur für Erwachsene:** Kingpin zeigt brutale Gewalt und hat eine sehr derbe Sprache. Auf der Disc ist ein eigenes
Programm, das die Level, Figuren, Bilder und Töne der PC-Demo liest und das Spiel nachbildet; vom Originalprogramm ist
nichts darauf. Die Leute können sich anders verhalten als im Original. Der Creator lädt die Demo (110 MB) aus dem
[Internet Archive](https://archive.org/details/KingpinLifeOfCrime), prüft ihre SHA-256 und zeigt die enthaltene Lizenz.
Das Umwandeln dauert etwa zwei Minuten.

Bis zu vier Spieler teilen sich den Bildschirm oder spielen über das Netz, auch mit PCs: Der Creator legt dafür den
Ordner `Kingpin_PC` mit dem Programm für Windows und Linux an. Das originale Kingpin kann nicht mitspielen. Die Musik ist neu, nicht die des Originals.
Nur in Flycast getestet, nicht auf einer echten Konsole. Die Vollversion geht nicht. Die Images enthalten Daten von
Xatrix und Interplay und sind nur für dich selbst. Steuerung und Stand: [quake2/README.md](../../quake2/README.md).

```sh
python tools/gdicreator/gdicreator.py --kingpin ZIEL --gdi
```

Nach Änderungen an einem der beiden: `make -C quake2 creator creator-pc SDL=ORDNER`.

### Aliens versus Predator

Der Creator lädt die Marine Demo, die Alien Demo und die Predator Demo von 1998 und 1999 (zusammen 146 MB) von
[archive.org](https://archive.org/details/AliensVersusPredatorMarineDemo), prüft ihre SHA-256 und bringt alle drei auf eine Disc. Die
Predator Demo liest er dort aus der CD einer Zeitschrift, nur ihre eigenen Dateien und nicht die ganze CD. Vorher zeigt er die
Bedingungen, denen du zustimmen musst. Aus den Archiven wird nichts ausgeführt. Es geht auch mit einem Ordner, in dem eine oder mehrere
der Demos liegen, ausgepackt oder als `.zip`. Das Umwandeln dauert Sekunden.

Das Spiel ist von Rebellion. Sein Quelltext und damit die Disc sind **nur für nicht kommerzielle Nutzung**. Nur für Erwachsene. Nur in
Flycast getestet, nicht auf einer echten Konsole. Die Vollversion geht nicht. Die Images enthalten Daten der Demos und sind nur für
dich selbst. Steuerung und Stand: [avp/README.md](../../avp/README.md).

```sh
python tools/gdicreator/gdicreator.py --avp ZIEL --gdi
python tools/gdicreator/gdicreator.py --avp ZIEL DEMOS --cdi
```

Nach Änderungen: `make -C avp creator`.

### Crazy Taxi 3

Der Creator lädt die kostenlose PC-Demo von 2004 (102 MB) von [archive.org](https://archive.org/details/SEGAPCDemo), prüft ihre SHA-256
und macht aus ihren Modellen, Bildern, Bewegungen, Klängen und ihrer Musik eine Disc: die Stadt bei Nacht, drei Minuten mit Angel. Das
Programm auf der Disc ist für dieses Projekt geschrieben. Aus der Demo wird nichts gestartet, und im Creator liegt nichts von ihr. Es
geht auch mit einem Ordner, in dem der Installer oder die ausgepackte Demo liegt. Das Umwandeln dauert etwa eine Minute.

Das ist ein Hobbyprojekt, nicht von Sega. **Die Lizenz der Demo ist streng**: Sie verbietet die Weitergabe und auch Analyse und
Bearbeitung. Ob du deine eigene Kopie für dich umwandeln darfst, hängt vom Recht deines Landes ab. Der Creator sagt das vor dem Download
und zeigt danach die Lizenz selbst, die auf Japanisch ist; beidem musst du zustimmen. Die Images enthalten Daten von Sega und sind nur
für dich selbst. Nur in Flycast getestet, nicht auf einer echten Konsole und nicht mit einem Controller.
Steuerung und Stand: [crazytaxi3/README.md](../../crazytaxi3/README.md).

```sh
python tools/gdicreator/gdicreator.py --crazytaxi3 ZIEL --gdi
python tools/gdicreator/gdicreator.py --crazytaxi3 ZIEL DEMO --cdi
```

Nach Änderungen: `make -C crazytaxi3/game creator`.

### Sonic Heroes

Der Creator lädt die PC-Demo von 2004 (139 MB) von [archive.org](https://archive.org/details/heroes_trial), prüft ihre SHA-256 und macht
aus Level, Figuren, Bewegungen, Bildern, Tönen und Musik eine Disc: Sonic, Tails und Knuckles in Seaside Hill. Das Programm auf der Disc ist
für dieses Projekt geschrieben. Aus der Demo wird nichts gestartet, und im Creator liegt nichts von ihr. Es ist ein Betrachter, in dem man
das Level durchspielen kann, nicht das vollständige Spiel. Es geht auch mit einem Ordner, in dem die heruntergeladene `.zip`, der Installer
daraus oder die installierte Demo liegt. Das Umwandeln dauert etwa eine Minute.

Deine eigene **Vollversion** geht genauso: Wähle den Ordner, in dem `dvdroot` liegt, und die Level, wenn du nicht alle willst. Andere Teams,
Filme und Bossgegner kommen mit; für die Filme muss FFmpeg auf deinem Computer sein. Mit einer Vollversion ist das **noch nicht getestet**.

Das ist ein Hobbyprojekt, nicht von Sega. **Die Lizenz des Spiels ist streng**: Sie verbietet die Weitergabe und auch, es zu zerlegen und zu
bearbeiten. Ob du deine eigene Kopie für dich umwandeln darfst, hängt vom Recht deines Landes ab. Der Creator sagt das vor dem Download und
zeigt danach die Lizenz selbst; beidem musst du zustimmen. Die Images enthalten Daten von Sega und sind nur für dich selbst. Nur in Flycast
getestet, nicht auf einer echten Konsole. Steuerung und Stand: [sonicheroes/README.md](../../sonicheroes/README.md).

```sh
python tools/gdicreator/gdicreator.py --sonicheroes ZIEL --gdi
python tools/gdicreator/gdicreator.py --sonicheroes ZIEL SPIEL --cdi
python tools/gdicreator/gdicreator.py SPIEL ZIEL --maps s01,s02 --gdi
```

Nach Änderungen: `make -C sonicheroes/viewer creator`.

### PureReality

Macht eine Disc aus einem Level **deines eigenen Spiels mit der Unreal Engine 4**: mit seinem Ort, seinen Figuren und Bewegungen, und darin
ein Tag von PureReality mit Arbeit, Laden, Schubladen, schnellen Tastenfolgen, Übungskampf, Tag und Nacht. Handlung und Regeln des Spiels
kommen nicht mit. Wähle den Ordner des Spiels oder seine `.pak`-Datei und auf Wunsch ein Level.

Nötig sind ein unverschlüsseltes Spiel (viele sind verschlüsselt, der Creator öffnet diese nicht), Unreal Engine 4.12 bis 4.27 und eine
erwachsene Figur mit Bewegungen zum Stehen und Gehen. Ein großes Level dauert ein bis drei Minuten und braucht etwa 2 GB Speicher. Die
Images enthalten Daten deines Spiels und sind nur für dich selbst. Nur in Flycast getestet, nicht auf einer echten Konsole.
Steuerung und Grenzen: [purereality/README.md](../../purereality/README.md).

```sh
python tools/gdicreator/gdicreator.py SPIEL --purereality ZIEL --gdi
python tools/gdicreator/gdicreator.py SPIEL --purereality ZIEL --maps LEVEL --cdi
```

Nach Änderungen: `make -C purereality/dc creator`.

### Wolfenstein: Enemy Territory

Das kostenlose Spiel mit **geteiltem Bildschirm für bis zu vier Spieler** an einer Konsole. Der Creator lädt Version 2.60b
(276 MB) von Splash Damage, prüft ihre SHA-256, zeigt die enthaltene Lizenz und macht weiter, wenn du zugestimmt hast. Aus
dem Installer wird nichts ausgeführt. Das Umwandeln dauert ein bis zwei Minuten. Für die PC-Demo von 2003 fand sich keine
direkte Quelle; ein Ordner damit sollte auch gehen, ist aber nicht getestet.

Es gibt keine Bots und kein Netzwerkspiel, also braucht es mindestens zwei Spieler. Mit mehreren Spielern ist es langsam:
in Flycast etwa 7 bis 11 Bilder pro Sekunde zu zweit, 4 bis 8 zu dritt oder viert. Nicht auf einer echten Konsole getestet.
Die Images enthalten Daten von id Software und Splash Damage und sind nur für dich selbst. Steuerung und Stand:
[et/README.md](../../et/README.md).

```sh
python tools/gdicreator/gdicreator.py --et ZIEL --gdi
```

Nach Änderungen an der Engine: `make -C et creator`.

### Medal of Honor: Allied Assault

Der Creator lädt die Einzelspieler-Demo (186 MB) aus dem [Internet Archive](https://archive.org/details/ea-mohaa-sp-demo),
prüft ihre SHA-256, zeigt die enthaltenen Bedingungen und macht weiter, wenn du zugestimmt hast. Aus dem Installer
wird nichts ausgeführt. Das Umwandeln dauert etwa eine Minute. Stimmen und Musik sind neu: Einer Demo, die eine
ältere Version geladen hat, fehlen sie, deshalb lädt der Creator sie einmal neu.

Gespielt wird die Mission der Demo. Speichern und Laden geht im Pausenmenü, auf einer Memory Card mit etwa 150
freien Blöcken; nach einer Niederlage geht es am letzten Checkpoint weiter. Untertitel sind abschaltbar. Nur in Flycast getestet, nicht auf einer echten Konsole. Die Vollversion geht
nicht. Die Images enthalten Daten von Electronic Arts und sind nur für dich selbst. Steuerung und Stand:
[mohaa/README.md](../../mohaa/README.md).

```sh
python tools/gdicreator/gdicreator.py --mohaa ZIEL --gdi
```

Nach Änderungen an der Engine: `make -C mohaa creator`.

### Medal of Honor: Spearhead

Die beiden Karten der kostenlosen Mehrspieler-Demo, Malta und Druckkammern, mit **geteiltem Bildschirm für zwei
Spieler** an einer Konsole: jeder gegen jeden, in Teams oder als Tauziehen auf Druckkammern. Es gibt keine Bots und kein
Netzwerkspiel. Die Demo liegt auf der CD einer Zeitschrift im
[Internet Archive](https://archive.org/details/PC_Gamer_Issue_118_January_2003_Disc_1); der Creator lädt nur ihren
Installer (149 MB), prüft seine SHA-256 und zeigt vorher die Bedingungen aus der Demo. Aus dem Installer wird nichts
ausgeführt. Das Umwandeln dauert etwa eine Minute.

Nur in Flycast getestet, nicht auf einer echten Konsole: etwa 30 Bilder pro Sekunde, vereinzelt langsamer auf
Druckkammern. Die Vollversion geht nicht. Die Images enthalten Daten von Electronic Arts und sind nur für dich selbst.
Steuerung und Stand: [mohaa/README.md](../../mohaa/README.md).

```sh
python tools/gdicreator/gdicreator.py --spearhead ZIEL --gdi
```

### Jedi Outcast und Jedi Academy

Zwei Discs, jede aus der kostenlosen Demo für einen Spieler: Star Wars Jedi Knight II: Jedi Outcast (70 MB, ein Level) und
Star Wars Jedi Knight: Jedi Academy (196 MB, zwei Level). **Neu dabei: geteilter Bildschirm für zwei Spieler**, zusammen oder gegeneinander.
Der Creator lädt die Demo aus dem Internet Archive, prüft ihre SHA-256, zeigt die Lizenz darin und macht weiter, wenn du sie
angenommen hast. Vom Installationsprogramm wird nichts ausgeführt. Das Umwandeln dauert ein bis zwei Minuten.

Die Lizenz der Demo von Jedi Outcast erlaubt nicht, sie zu verändern oder abgeleitete Werke zu erstellen. Lies sie, bevor du sie
annimmst, und behalte die Images für dich: Sie enthalten Daten von LucasArts und Raven Software.

Nur in Flycast getestet, nicht auf einer echten Konsole. Meist etwa 30 Bilder pro Sekunde: allein 46 in Jedi Outcast und 28 bis 38 in Jedi Academy (23, wo viel zu sehen ist), zu zweit 23 bis 29, im Freien auf Tatooine aber nur 17 bis 18. Speichern geht im Pausemenü: drei Plätze auf einer Memory Card in Anschluss A1; auf eine leere passen drei Spielstände von Jedi Academy (je etwa 52 Blöcke) oder zwei von Jedi Outcast (je etwa 88).
Die Vollversionen laufen nicht. Tasten und Stand: [jediknight/README.md](../../jediknight/README.md).

```sh
python tools/gdicreator/gdicreator.py --jk2 ZIEL --gdi
python tools/gdicreator/gdicreator.py --ja ZIEL --gdi
```

Nach Änderungen an der Engine: `make -C jediknight creator GAME=jk2` (oder `ja`).

### Cro-Mag Rally

Das vollständige Rennspiel von Pangea Software in der freien Neuausgabe von Iliyas Jorio, mit neun Strecken, acht Arenen
und geteiltem Bild für bis zu vier Spieler mit je einem Controller. Der Creator lädt es (144 MB), sobald du die Lizenz
angenommen hast. Es steht unter CC BY-NC-SA 4.0: Discs darfst du unter denselben Bedingungen weitergeben, aber nicht
verkaufen. Nur in Flycast getestet, dort sind es gleichmäßige 60 Bilder pro Sekunde, zu viert auf etwa der Hälfte der 17 Strecken und
Arenen zeitweise oder ganz gleichmäßige 30. Mehr:
[cromag/README.md](../../cromag/README.md).

```sh
python tools/gdicreator/gdicreator.py --cromag ZIEL --gdi
```

Nach Änderungen: `make -C cromag creator`.

### Redline Atlas

Ein Rennspiel aus diesem Projekt, vollständig mit drei eigenen Strecken und Autos, einem Road Book mit 24 Prüfungen, Verkehr
und Polizei. Aus den kostenlosen PC-Demos von Need for Speed III und Need for Speed II SE nimmt der Creator zwei Strecken, die Corvette, einen
Polizeiwagen, Instrumente, Klänge, Sprache und ein Musikstück dazu. Er lädt sie aus dem Internet Archive (24 MB,
[III](https://archive.org/details/need-for-speed-demo-coll-windows), [II SE](https://archive.org/details/NFS2SEA)), prüft ihre SHA-256, zeigt den Hinweis des Herstellers darin
und macht weiter, sobald du ihn angenommen hast. Ausgeführt wird daraus nichts. „Nur was zum Spiel gehört“ (`--without-demos`) lässt sie weg.

Oder gib ihm einen Ordner oder ein .zip mit Need for Speed II, II SE, III oder Brennender Asphalt für den PC, dann kommen deren Strecken,
Himmel, Autos, Klänge, Musik, Sprache, Bilder und Filme dazu (Filme brauchen FFmpeg auf deinem PC). Behalte alle solchen Discs für dich.
Der Import ist mit diesen beiden Demos getestet, Filme, bewegte Objekte und Brennender Asphalt nur mit eigenen Testdateien; die Disc nur in
Flycast. Mehr:
[redline/README.md](../../redline/README.md).

```sh
python tools/gdicreator/gdicreator.py --redline ZIEL --gdi
python tools/gdicreator/gdicreator.py --redline ZIEL --gdi --without-demos
python tools/gdicreator/gdicreator.py ORDNER_ODER_ZIP --redline ZIEL --gdi
```

Nach Änderungen: `make -C redline creator`.

### Sega Saturn

Ein Emulator, der ein Spiel des Sega Saturn auf der Dreamcast startet, ohne BIOS. Gib ihm das Image deiner eigenen Disc: CUE mit BIN oder WAV,
CCD mit IMG oder eine einzelne ISO-, BIN- oder IMG-Datei. Musikspuren bleiben Musikspuren; wähle dafür die CUE oder CCD, eine BIN allein
weiß nichts von Musik (liegt die CUE daneben, nimmt der Creator sie). Behalte solche Discs für dich.

**Ohne Spiel** entsteht eine Disc, die nach einer originalen Saturn-CD fragt: Deckel auf, Disc wechseln, Deckel zu.
Ob das Laufwerk einer echten Dreamcast dabei mitmacht, ist **nicht geprüft**. Ein Emulator zeigt nur den Ablauf.

Nicht jedes Spiel wird gehen, und schwere Szenen laufen langsamer als auf dem Saturn. Was probiert wurde und wie schnell es war, nur in Flycast,
steht in [saturn/README.md](../../saturn/README.md).

```sh
python tools/gdicreator/gdicreator.py SPIEL.cue --saturn ZIEL --gdi
python tools/gdicreator/gdicreator.py --saturn ZIEL --cdi
```

Nach Änderungen: `make -C saturn creator`.

### Neo Geo

Ein Emulator für Discs des Neo Geo CD und für Module (AES und MVS), ohne BIOS. Gib ihm ein Spiel oder einen Ordner: `.neo`-Dateien, ZIP-Dateien
oder Ordner mit den ROMs eines Moduls (`p1`, `s1`, `m1`, `v1`, `c1`, `c2` …) und CUE-, CCD- oder ISO-Images von Discs. Bei mehreren Spielen gibt es
ein Menü. Die Musik der Discs kommt als CD-Spuren mit. **Ohne Spiel** entsteht eine Disc, die nach einer originalen CD des Neo Geo CD fragt.
Module mit Schutzchip laufen nicht. Gib nur Discs mit Spielen weiter, die du weitergeben darfst.
Nur in Flycast getestet; was probiert wurde und wie schnell es war, steht in [neogeo/README.md](../../neogeo/README.md).

```
python tools/gdicreator/gdicreator.py ORDNER_ODER_SPIEL --neogeo ZIEL --gdi --cdi
python tools/gdicreator/gdicreator.py --neogeo ZIEL --cdi
```

Nach Änderungen: `make -C neogeo creator`.

### PC Engine CD

Ein Emulator für die PC Engine und das TurboGrafx-16 mit ihren CD-Laufwerken, **ohne BIOS und ohne System Card**. Er nimmt CDs (CUE mit BIN
oder WAV, CCD mit IMG oder eine einzelne ISO-, BIN- oder IMG-Datei) und HuCards (`.pce`, `.sgx`, auch in `.zip`). Gib ihm eine Datei oder einen Ordner mit
beliebig vielen davon: Bei mehr als einem Spiel startet die Disc mit einer Liste, und im Creator wählst du, was auf die Disc kommt. Musikspuren bleiben
Musikspuren der Dreamcast-Disc. Alle CDs zusammen dürfen 94 davon haben.

**CD-Wechsel:** Das Menü (L + R + Start) legt im laufenden Spiel eine andere CD der Disc ein, für Spiele auf zwei CDs.

**Ohne Spiel** entsteht eine Disc, die nach einer originalen CD der PC Engine fragt: Deckel auf, Disc wechseln, Deckel zu.
Ob das Laufwerk einer echten Dreamcast dabei mitmacht, ist **nicht geprüft**.

Was probiert wurde und wie schnell es war, nur in Flycast, steht in [pcecd/README.md](../../pcecd/README.md).
Gib nur Discs weiter, deren Spiele du weitergeben darfst.

```sh
python tools/gdicreator/gdicreator.py SPIEL.cue --pcecd ZIEL --gdi
python tools/gdicreator/gdicreator.py ORDNER --pcecd ZIEL --cdi
python tools/gdicreator/gdicreator.py --pcecd ZIEL --cdi
```

Nach Änderungen: `make -C pcecd creator`.

### Mega Drive, Mega CD und 32X

Ein Emulator für Module des Mega Drive und des 32X und für Discs des Mega CD (Sega CD) und des CD 32X, ohne BIOS oder Firmware der Konsolen.
Gib ihm ein Spiel oder einen Ordner mit beliebig vielen: `.md`, `.gen`, `.bin`, `.smd`, `.32x`, auch in ZIP-Dateien, und Discs als CUE mit BIN
oder WAV, CCD mit IMG oder ISO. Bei mehreren Spielen beginnt die Disc mit einer Liste. Musikspuren bleiben Musikspuren; wähle dafür die CUE
oder die CCD.

**Discs wechseln:** L + R + Start öffnet das Menü, „Disc wechseln“ zeigt die anderen Discs auf deiner Dreamcast-Disc. Das Spiel merkt einen
offenen Deckel und danach die neue Disc, wie auf der Konsole. Lege dafür alle Discs eines Spiels in einen Ordner.

**Spielstände an beliebiger Stelle:** „Stand sichern“ und „Stand laden“ im selben Menü, drei Plätze je Spiel, auf allen vier Systemen. Sie
bleiben, bis du ausschaltest oder ein anderes Spiel startest. Kleine, wie sie die meisten Spiele des Mega Drive haben, kommen auch auf die Memory Card.

Mega-Drive-Spiele laufen bis auf wenige Ausnahmen mit vollem Tempo. Für das **32X** ist die Dreamcast nicht in allem stark genug: Sie zeigt
weniger Bilder, und danach bekommen die beiden SH-2 weniger zu tun als auf der Konsole. Was probiert wurde und wie schnell es war, nur in
Flycast und nie auf einer echten Konsole, steht in [megadrive/README.md](../../megadrive/README.md). Gib nur Discs mit Spielen weiter, die du
weitergeben darfst.

```sh
python tools/gdicreator/gdicreator.py ORDNER_ODER_SPIEL --megadrive ZIEL --gdi --cdi
python tools/gdicreator/gdicreator.py ORDNER --megadrive ZIEL --cdi --maps "MD/Titel 1,CD/Titel 2"
```

Nach Änderungen: `make -C megadrive creator`.

### Amiga CD32

Ein Emulator für den Amiga CD32 auf der Dreamcast. **Kickstart und Firmware braucht er nicht**: An ihre Stelle tritt das freie System AROS, das nichts von
Commodore enthält. Gib ihm einen Ordner oder eine einzelne Datei mit

- Images deiner eigenen CDs für den CD32: CUE mit BIN oder WAV, CCD mit IMG oder eine einzelne ISO-, BIN- oder IMG-Datei. Musikspuren bleiben Musikspuren
- Spielen und Demos für den Amiga 1200, wie sie im [Aminet](https://aminet.net) liegen: `.lha` oder `.zip` oder ein ausgepackter Ordner. Aus jedem macht der Creator eine startende CD
- Installationen für [WHDLoad](https://www.whdload.de), gepackt oder nicht: Der Creator holt WHDLoad von dessen Seite oder nimmt eine `WHDLoad_usr.lha` daneben.
  Installationen, die ein Kickstart-ROM verlangen, lässt er weg und sagt es

Bis zu 999 passen auf eine Disc, solange der Platz reicht, und eine Liste lässt dich wählen. Ab 14 Titeln ist sie nach dem Alphabet geordnet, und L und R springen von Buchstabe zu Buchstabe. **Die CD lässt sich wechseln, während ein Programm läuft:** L + R + Start, „CD wechseln“. Die CD
im Laufwerk steht auch auf der Liste: Deckel auf, CD des CD32 hinein, Deckel zu. Ob das Laufwerk einer echten Dreamcast dabei mitmacht, ist
**nicht geprüft**. Ganz ohne Image entsteht eine Disc, die nur nach so einer CD fragt.

Spiele sichern auf die VMU. Das Menü hält auch den Stand eines laufenden Programms an jeder Stelle fest und holt ihn zurück, bis zum Ausschalten.
Controller, Maus und Tastatur gehen. Startet der Creator das falsche Programm eines Archivs, nennt eine Datei `CD32.INI`
daneben das richtige:

```ini
[Galaxians.lha]
start = Galaxians/Galaxians
pad = joystick
```

Außerdem gibt es `title`, `workbench` (yes), `pad` (cd32, joystick, mouse), `tv` (pal, ntsc) und `memory` (2, 4, 6, 8), alles freiwillig.

Getestet nur in Flycast, mit Software, die frei weitergegeben werden darf, und mit keinem Kaufspiel: Was probiert wurde und wie schnell es war, steht in
[cd32/README.md](../../cd32/README.md). Nicht jedes Programm läuft. Behalte Discs mit gekauften Spielen für dich.

```sh
python tools/gdicreator/gdicreator.py ORDNER --cd32 ZIEL --gdi
python tools/gdicreator/gdicreator.py --cd32 ZIEL --cdi
```

Nach Änderungen: `make -C cd32 creator`.

### PlayStation

Ein Emulator, der Discs und Homebrew der ersten PlayStation auf der Dreamcast startet, ohne BIOS von Sony: OpenBIOS ist dabei. Gib ihm eine Disc
(CUE mit BIN, CCD mit IMG, ISO), ein Programm (PS-X EXE) oder einen Ordner mit vielen davon. Bei mehreren gibt es am Anfang eine Liste.
Musikspuren bleiben Musikspuren, wenn du die CUE oder CCD wählst. Images gekaufter Spiele behältst du für dich.

**Disc-Wechsel:** L + R + START öffnet das Menü. „Disc wechseln“ öffnet den Deckel der nachgebildeten PlayStation und legt eine andere Disc
desselben Images ein, für Spiele mit mehreren Discs. **Ohne Spiel** entsteht eine Disc, die nach einer originalen PlayStation-CD fragt: Deckel auf,
Disc wechseln, Deckel zu. Der Wechsel innerhalb eines Images ist in Flycast geprüft, der Weg mit einer originalen CD ließ sich **nicht prüfen**.

Nicht jedes Spiel läuft, und nicht jedes mit vollem Tempo. Was probiert wurde und wie schnell es war, nur in Flycast, steht in
[playstation/README.md](../../playstation/README.md).

```sh
python tools/gdicreator/gdicreator.py DISC_ODER_ORDNER --playstation ZIEL --gdi
python tools/gdicreator/gdicreator.py DISC_ODER_ORDNER --playstation ZIEL --gdi --maps "TITEL 1,TITEL 2"
python tools/gdicreator/gdicreator.py --playstation ZIEL --cdi
```

Nach Änderungen: `make -C playstation creator`.

### Nintendon't

Ein Emulator für Homebrew des N64, ohne BIOS. Gib ihm eine ROM (`.z64`, `.n64`, `.v64`), eine ZIP-Datei oder einen Ordner damit. Bei mehreren ROMs
beginnt die Disc mit einer Liste. Welche auf die Disc kommen, wählst du im Creator.

Viele kleine Programme laufen in vollem Tempo, größere mit 3D oder eigenen Programmen für den Signalprozessor nicht. Was gemessen wurde, nur in
Flycast, steht in [nintendont/README.md](../../nintendont/README.md). Gib nur Discs mit ROMs weiter, die du weitergeben darfst.

```sh
python tools/gdicreator/gdicreator.py ORDNER_ODER_ROM --nintendont ZIEL --gdi --cdi
python tools/gdicreator/gdicreator.py ORDNER --nintendont ZIEL --cdi --maps "Titel 1,Titel 2"
```

Nach Änderungen: `make -C nintendont creator`.

### Atari Jaguar

Ein Emulator für Homebrew von Atari Jaguar und Jaguar CD, ohne BIOS. Gib ihm ein Modul oder Programm (`.j64`, `.jag`, `.rom`, `.bin`, `.cof`, `.abs`),
eine ZIP-Datei damit, das Image einer CD (`.cue` mit `REM SESSION` oder `.cdi`) oder einen Ordner. Bei mehreren beginnt die Disc mit einer Liste.
CDs lassen sich wechseln: im Menü (L + R + Start) oder mit einer anderen Disc bei offenem Deckel.
Dasselbe Menü sichert und lädt Spielstände, einen je Spiel: im Speicher, und auf der Memory Card, wenn sie klein genug sind.

Viele Programme laufen in vollem Tempo, andere nicht. Was gemessen wurde, nur in Flycast, steht in [jaguar/README.md](../../jaguar/README.md).
Gib nur Discs mit Spielen weiter, die du weitergeben darfst.

```sh
python tools/gdicreator/gdicreator.py ORDNER_ODER_DATEI --jaguar ZIEL --gdi --cdi
python tools/gdicreator/gdicreator.py ORDNER --jaguar ZIEL --cdi --maps "Titel 1,Titel 2"
```

Nach Änderungen: `make -C jaguar creator`.

### 3DO

Ein Emulator für das 3DO, ohne BIOS oder Firmware der Konsole: Discs starten mit dem freien opera-boot. Gib ihm ein Image (`.iso`, `.bin`, `.img`, `.cue`),
eine ZIP-Datei oder einen Ordner damit. Bei mehreren beginnt die Disc mit einer Liste. Die Disc wechselst du im Menü (L + R + Start) oder am
Deckel; ein Spiel mit mehreren Discs stand zum Testen nicht zur Verfügung.

Im Menü sicherst und lädst du auch Spielstände, sie bleiben bis zum Ausschalten.

Die probierten Spiele halten das volle Tempo, schwere mit weniger Bildern. Was probiert wurde und wie schnell es war, nur in Flycast, steht in [threedo/README.md](../../threedo/README.md). Der Emulator ist **nur für nicht
kommerzielle Nutzung**. Gib nur Discs mit Spielen weiter, die du weitergeben darfst.

```sh
python tools/gdicreator/gdicreator.py ORDNER_ODER_IMAGE --threedo ZIEL --gdi --cdi
python tools/gdicreator/gdicreator.py ORDNER --threedo ZIEL --gdi --maps "Titel 1,Titel 2"
```

Nach Änderungen: `make -C threedo creator`.

### Sodium Nights

Ein Straßenrennspiel aus diesem Projekt: eine Stadt bei Nacht mit Rundkurs und Drag-Strecke, drei Autos, zwölf Nächte Karriere, eine Garage
mit Teilen und Tuning, dazu zwei Spieler auf einem Bildschirm. Hast du die PC-Demo von Need for Speed Underground, gib dem Creator ihren Ordner:
entpackt, die `.exe`, wie sie verteilt wurde, eine ZIP oder die Teile `.001`, `.002` … Dann kommen Stadt, Autos, Anbauteile, Folien, Felgen,
Verkehr, Klänge und Musik daraus mit; das dauert ein bis zwei Minuten. Der Creator lädt für dieses Spiel nichts herunter, und aus der Demo wird
nichts gestartet. Behalte so eine Disc für dich. Der Import ist mit einer Demo getestet, die Disc nur in Flycast. Mehr:
[sodium/README.md](../../sodium/README.md).

```sh
python tools/gdicreator/gdicreator.py --sodium ZIEL --gdi
python tools/gdicreator/gdicreator.py ORDNER_MIT_DEMO --sodium ZIEL --gdi
```

Nach Änderungen: `make -C sodium creator`.

### TORCS

The Open Racing Car Simulator 1.3.7 mit 36 Strecken und 13 Autos, für einen bis vier Spieler auf einem Bildschirm und
höchstens acht Autos. Es braucht keine Daten und ist in einer Sekunde fertig. Enthalten sind nur Strecken und Autos unter der
Free Art License; die Liste der Urheber liegt auf der Disc ([CREDITS.md](../../torcs/CREDITS.md)). Nur in Flycast getestet.
Mehr: [torcs/README.md](../../torcs/README.md).

```sh
python tools/gdicreator/gdicreator.py --torcs ZIEL --gdi
```

Nach Änderungen: `make -C torcs creator`.

### Dullsville Drift und SPALTZEIT

Zwei Spiele aus diesem Projekt, ein Rennspiel und ein Shooter. Sie brauchen keine Daten und sind in einer Sekunde
fertig. SPALTZEIT nutzt freie Modelle anderer, die Liste der Urheber liegt auf der Disc
([CREDITS.md](../../spaltzeit/CREDITS.md)). Nur in Flycast getestet. Mehr: [dullsville/README.md](../../dullsville/README.md),
[spaltzeit/README.md](../../spaltzeit/README.md).

```sh
python tools/gdicreator/gdicreator.py --dullsville ZIEL --gdi
python tools/gdicreator/gdicreator.py --spaltzeit ZIEL --gdi
```

Nach Änderungen: `make -C dullsville creator`, `make -C spaltzeit creator`.

### Stunt Rally

Das freie Rallyespiel von CryHam und anderen: 18 Strecken, 13 Fahrzeuge, fünf Pokale, mit der Fahrphysik des Originals. Nichts
umzuwandeln, in Sekunden fertig. Alle Urheber stehen in `CREDITS.TXT` auf der Disc. Nur in Flycast getestet.
Mehr: [stuntrally/README.md](../../stuntrally/README.md).

```sh
python tools/gdicreator/gdicreator.py --stuntrally ZIEL --gdi
```

Nach Änderungen: `make -C stuntrally creator`.

### Command & Conquer: Renegade

Der Creator lädt die Mehrspieler-Demo (93 MB) aus dem [Internet Archive](https://archive.org/details/SetupReleasePCGamer),
prüft ihre SHA-256, zeigt die enthaltene Lizenz und macht weiter, wenn du zugestimmt hast. Aus dem Installer
wird nichts ausgeführt. Das Umwandeln dauert etwa eine Minute.

Gespielt wird die Karte „Under“ mit Bots und mit Fahrzeugen zum Kaufen und Fahren; ein Netzwerkspiel gibt es nicht. Nur in Flycast getestet,
nicht auf einer echten Konsole. Die Vollversion geht nicht. Die Images enthalten Daten von Electronic Arts und
sind nur für dich selbst. Steuerung und Stand: [renegade/README.md](../../renegade/README.md).

```sh
python tools/gdicreator/gdicreator.py --renegade ZIEL --gdi
```

Nach Änderungen am Programm: `make -C renegade creator`.

### Racer

Der Fahrsimulator von Ruud van Gaal mit seiner Originalphysik. Der Creator zeigt die Lizenz, lädt nach deiner Zustimmung Auto und
Strecke (8 MB) von [racer.nl](http://www.racer.nl) und prüft ihre SHA-256. Aus deinem eigenen Ordner von Racer 0.5 kommen alle
Autos in `data/cars` und Strecken in `data/tracks` mit, auch viele für neuere Versionen von Racer; sehr große Strecken bleiben weg.
Es gibt einen geteilten Bildschirm für zwei, Wiederholungen und ein Netzwerkspiel für bis zu vier Konsolen. In Flycast getestet,
nicht auf einer echten Konsole. **Nur für nicht kommerzielle Zwecke: Weder das Programm noch die Discs dürfen verkauft werden.**
Steuerung und Stand: [racer/README.md](../../racer/README.md).

```sh
python tools/gdicreator/gdicreator.py --racer ZIEL --gdi
```

Nach Änderungen am Programm: `make -C racer creator`.

### Speed Dreams

Der freie Rennsimulator mit seiner Originalphysik, seinen Gegnern und Strecken: neun Sportwagen, 14 Strecken, bis zu sieben
Gegner und ein bis vier Spieler an einem Bildschirm. Der Creator zeigt die Lizenz, lädt danach zwei Quelltext-Archive (950 MB) von
[SourceForge](https://sourceforge.net/projects/speed-dreams/) und prüft ihre SHA-256. Beim Arbeiten braucht er 5,5 GB Platz, das
Umwandeln dauert etwa eine Minute. Mit dem ersten Archiv allein (`…-src-base-…`), ausgepackt in deinem eigenen Ordner, gibt es
eine Strecke. Getestet nur in Flycast, nicht auf einer echten Konsole. Steuerung und Stand:
[speeddreams/README.md](../../speeddreams/README.md).

```sh
python tools/gdicreator/gdicreator.py --speeddreams ZIEL --gdi
```

Nach Änderungen am Programm: `make -C speeddreams creator`.

### Webbrowser

Eine Disc mit
einem Webbrowser (NetSurf mit JavaScript). Spieldaten braucht sie nicht. Die
Konsole braucht einen Breitband- oder LAN-Adapter, das Modem geht nicht. Der
Browser startet auf Englisch, im Menü lässt er sich auf Deutsch umstellen.
Einstellungen, Lesezeichen und Anmeldungen (Cookies) bleiben auf der Memory Card,
unverschlüsselt. YouTube
hat eine eigene Suche und einen Player (144p). Mit echten Videos über das Netzwerk
ist er noch ungetestet: Spielt eines nicht, prüft Y beim Start der Konsole, ob der
Anschluss die Adressen der Videos bekommt.

```sh
python tools/gdicreator/gdicreator.py --browser ZIEL --gdi --homepage example.com
```

Ob Zertifikate abgelaufen sind, prüft der Browser nicht. Nach Änderungen in
`browser/`: `browser/build.sh && browser/creator.sh`. Mehr in
[docs/BROWSER.md](../../docs/BROWSER.md).

### QRX OS One mit eigenen Programmen

Eine Disc mit [QRX OS One für Dreamcast](../../qrxos/README.md),
einem Desktop, der Programme für Windows (32 Bit), Amiga (68k) und Linux (i386) ausführt.
Dort fügst du deine Programme hinzu: Dateien, Ordner oder Archive (`.zip`, `.lha`,
`.exe`-Dateien, die Zip-Archive sind). Der Creator erkennt, wofür sie sind, und legt
sie auf der Disc in `Windows`, `Amiga` oder `Linux` ab, jedes in einem eigenen Ordner.
„Nach“ ändert das. Vor Programmen für DOS, 16-Bit-Windows, 64 Bit und PowerPC
warnt er, denn die laufen nicht. Setup-Programme haben keine Festplatte, auf die sie
installieren könnten: Solche Software vorher am Rechner installieren oder entpacken und den
Ordner hinzufügen. Die Konsole hat 16 MB Speicher, das begrenzt, was läuft.

```sh
python tools/gdicreator/gdicreator.py --qrx ZIEL --gdi --windows doom95.zip --amiga iGame.lha
python tools/gdicreator/gdicreator.py --qrx ZIEL --cdi --payload ORDNER --startup "Windows/calc.exe"
```

`--payload` erkennt das System selbst. `--startup` startet etwas gleich mit der Konsole.
Images mit fremder Software sind nur für dich, außer ihre Lizenz erlaubt die Weitergabe.
Nach Änderungen in `qrxos/`: `make -C qrxos disc && qrxos/tools/creator.sh`.

### The Dark Mod

Stattdessen den Ordner mit `tdm_base01.pk4` wählen. Die Liste zeigt dann die
Missionen aus dessen Ordner `fms`. **Mission hinzufügen …** nimmt weitere auf:
einfach die `.pk4`-Dateien auswählen, zum Beispiel von
[thedarkmod.com](https://www.thedarkmod.com/missions/). Noch kein Spiel? Der Download (`--get-tdm ORDNER`) holt Version 2.0, 2,4 GB, von
den Servern des eigenen Installers, sobald du die Lizenz angenommen hast. Bricht
es ab, einfach neu starten: Fertige Dateien bleiben. Der Spielordner bleibt
unverändert. Jede gewählte Mission bekommt ein eigenes Image, das dauert jeweils
etwa fünf Minuten.

```sh
python tools/gdicreator/gdicreator.py DARKMOD ZIEL --gdi --mission meine_mission.pk4
```

Der Port basiert auf Version 2.0. Verlangt eine Mission eine neuere, warnt das
Programm; sie läuft dann vielleicht nicht. Alle Missionen der offiziellen Liste
sind ausprobiert: [docs/TDM_COMPATIBILITY.md](../../docs/TDM_COMPATIBILITY.md). Die Daten sind
kostenlos, haben aber eigene Lizenzen: Images nicht weitergeben. Mehr in
[docs/THE_DARK_MOD.md](../../docs/THE_DARK_MOD.md). Der Quelltext
zu `resources/tdm` liegt im Branch `the-dark-mod-dc`, nach Änderungen dort:
`make -C dc GAME=tdm creator`.
