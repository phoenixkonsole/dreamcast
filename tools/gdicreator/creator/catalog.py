"""What the creator can put on a disc. (c) 2026 Pascal Papara. GPL v3.

The English texts are keys for lang.tr. A picture of every entry, taken from
the current version on the Dreamcast, is resources/shots/KEY.png.
"""

from __future__ import annotations

import importlib
import os
from typing import NamedTuple

from .build import RESOURCES

DEMO, FREE, SYSTEM = "demo", "free", "system"
GROUPS = ((DEMO, "Games with a free demo", "The creator downloads the demo. With some games your own copy works as well."),
          (FREE, "Free games", "Complete games, no game data of others needed."),
          (SYSTEM, "Programs", "Discs for more than playing."))


class Entry(NamedTuple):
    key: str            # also the name of the module
    name: str
    group: str
    short: str          # on the card
    text: str           # on the page
    size: int = 0       # MB to download, 0: nothing
    own: str = ""       # what the folder of the player can hold, "": there is none
    lists: str = ""     # what the player can choose from the data
    folder: str = ""    # below the output folder, for what is downloaded; "": the module knows
    keep: bool = False  # can keep intermediate files
    space: str = ""     # needed for the download
    bare: bool = False  # complete without the download
    alone: str = ""     # what "bare" means, when it is not a game of its own
    files: str = ""     # what the player picks is one of these files, not a folder
    folders: bool = False  # or a folder full of them

    @property
    def module(self):
        return importlib.import_module("." + {"doom3": "demo"}.get(self.key, self.key), __package__)

    @property
    def picture(self) -> str:
        return os.path.join(RESOURCES, "shots", self.key + ".png")


ENTRIES = (
    Entry("doom3", "Doom 3", DEMO, "The horror classic by id Software",
          "The whole campaign of your own copy, or the first level with the free demo. With real-time light and shadow.",
          485, "Folder of Doom 3 or of its demo (pak000.pk4 or demo00.pk4)", "Maps", "Doom3Demo", True, "2.5 GB"),
    Entry("mohaa", "Medal of Honor: Allied Assault", DEMO, "A mission in Normandy, 1944",
          "The mission of the free demo: a village behind the front, with the soldiers, scripts and weapons of the original.",
          186, "Folder of the demo (its .pk3 files)"),
    Entry("rtcw", "Return to Castle Wolfenstein", DEMO, "Escape from the castle",
          "The first levels of the campaign from the free demo, with film scenes, music and saving to the memory card.",
          118, "Folder of the demo (pak0.pk3)"),
    Entry("quake2", "Quake II", DEMO, "Alone against the Strogg",
          "The three levels of the free demo, which follow each other, also for up to four players. Save in the middle of a level on the memory card.",
          39, "Folder of the demo (pak0.pak)"),
    Entry("kingpin", "Kingpin: Life of Crime", DEMO, "Gangs, pipes and pistols, for adults only",
          "The levels of the demo in Skidrow: talk, hire people, trade and fight, also with up to four players. "
          "For adults only: brutal violence and very coarse language.",
          110, "Folder of the demo (pak0.pak)"),
    Entry("spearhead", "Medal of Honor: Spearhead", DEMO, "Split screen for two soldiers",
          "The maps Malta and Druckkammern of the free demo for several players. Two of you share one screen, "
          "every one for himself, in teams, or in Tug of War. There are no bots, so it needs company.",
          149, "Folder of the demo (pak1.pk3)", space="2 GB"),
    Entry("avp", "Aliens versus Predator", DEMO, "Marine, Alien or Predator: all three demos",
          "The three free demos on one disc: as a Marine with motion tracker and pulse rifle, as an Alien on walls and ceilings, and as a cloaked Predator. "
          "Game by Rebellion. For non-commercial use only. For adults only.",
          146, "Folder of one or more of the demos, unpacked or as .zip"),
    Entry("crazytaxi3", "Crazy Taxi 3", DEMO, "Three crazy minutes in Glitter Oasis",
          "The way through the PC demo of 2004 with its own data: Angel, the city at night, customers and groups, traffic, dash and drift. "
          "A hobby project, not by Sega. The licence of the demo is strict, the creator shows it before.",
          102, "Folder with the demo: its installer (.exe) or unpacked", space="1 GB"),
    Entry("sonicheroes", "Sonic Heroes", DEMO, "Three at once through Seaside Hill",
          "The level of the PC demo of 2004 with its own data: Sonic, Tails and Knuckles, rings, enemies, loops, rails and the team attack. "
          "With your own full version more levels, teams, films and bosses, not tested yet. "
          "A hobby project, not by Sega, and not the complete game. The licence is strict, the creator shows it before the download.",
          139, "Folder of the game for the PC (with dvdroot), or with its demo (.zip, .exe)", "Levels", space="1 GB"),
    Entry("jk2", "Jedi Knight II: Jedi Outcast", DEMO, "Kyle Katarn against the Empire, for one or two",
          "The level of the free demo with weapons, lightsaber and the Force. One or two players on one screen, together or against each other.",
          70, "Folder of the demo (assets0.pk3)"),
    Entry("ja", "Jedi Knight: Jedi Academy", DEMO, "A student of the Force, for one or two",
          "The two levels of the free demo, Tatooine and Corellia. One or two players on one screen, together or against each other.",
          196, "Folder of the demo (assets0.pk3)", space="2.5 GB"),
    Entry("sam", "Serious Sam: The First Encounter", DEMO, "Hordes of monsters in Egypt",
          "The levels of the demo, or your own copy of the full game. Save in the middle of a level on the memory card.",
          83, "Folder of the game or of its demo (.gro files)", "Levels", "SeriousSamDemo"),
    Entry("descent3", "Descent 3", DEMO, "Free flight through tunnels and canyons",
          "The level of the free demo with briefing, map and music, and two arenas for the network game.",
          45, "Folder of the demo (d3demo.hog)"),
    Entry("renegade", "Command & Conquer: Renegade", DEMO, "GDI against Nod in first person",
          "The map Under of the free demo, with the bases of both sides, vehicles, and bots as team mates and enemies.",
          93, "Folder of the demo (ALWAYS.DAT)"),
    Entry("tdm", "The Dark Mod", FREE, "A thief in the night",
          "A free stealth game with more than 200 missions. One mission makes one image; you can add missions of your own.",
          2400, "Folder of The Dark Mod (tdm_base01.pk4)", "Missions", "TheDarkMod200", True, "4 GB"),
    Entry("et", "Wolfenstein: Enemy Territory", FREE, "Axis against Allies for up to four players",
          "The free game with its six levels, for one to four players on one screen. There are no bots and no network game, "
          "so it needs company.",
          276, "Folder of the game or of its test version (pak0.pk3)", "Maps"),
    Entry("dullsville", "Dullsville Drift", FREE, "Arcade racing in the dullest town in the world",
          "An open island with traffic, rivals, boost and crashes, drawn like a comic. Races, chases and a radio with ten stations."),
    Entry("cromag", "Cro-Mag Rally", FREE, "Cavemen race for up to four players",
          "The complete game by Pangea Software in its free new edition: nine tracks, eight arenas, "
          "split screen for two to four players, tournament and battles.",
          144, "Folder of Cro-Mag Rally (with the folder Data)"),
    Entry("redline", "Redline Atlas", FREE, "Road racing by day, dusk and night",
          "Three tracks and three cars of its own, a road book with 24 events, traffic, police, and patrols in which you are the police. "
          "Two tracks, a car, sounds, speech and music come along from the free demos of Need for Speed II and III, or more from "
          "your own copy of these or of High Stakes for the PC.",
          24, "Folder with the game or demo, or with its .zip", bare=True),
    Entry("sodium", "Sodium Nights", FREE, "Street racing through a city at night",
          "A city, three cars and a drag strip of its own, twelve nights of circuit, knockout, drift and drag, a garage with paint, vinyls, "
          "body kits, rims, neon and tuning, and two players on one screen. City, cars, sounds and song come along from your own copy of the "
          "PC demo of Need for Speed Underground.",
          0, "Folder with the demo: unpacked, its .exe, a .zip or the parts .001, .002 …", bare=True),
    Entry("racer", "Racer", FREE, "Simulation of a sports car, alone, against others or for two",
          "The car simulator by Ruud van Gaal with its original physics: a Renault Alpine A110 on the track Carlswood. Race against three "
          "opponents, against the clock, with two on one screen or with up to four consoles over the network. Other cars and tracks for Racer come along from your folder. "
          "For non-commercial use only.",
          8, "Folder of Racer 0.5 (racer.ini)"),
    Entry("speeddreams", "Speed Dreams", FREE, "Racing simulator with 14 tracks, for up to four players",
          "The free simulator with its original physics, drivers and tracks: nine sports cars, circuits, country roads and ovals. "
          "Races against up to seven opponents, practice, and one to four players on one screen.",
          950, "Folder of the source archives of Speed Dreams 2.3.0", space="5.5 GB"),
    Entry("stuntrally", "Stunt Rally", FREE, "Rally with jumps, loops and glass pipes",
          "18 tracks from the jungle to Mars, five cups and 13 vehicles from the rally car to the hovercraft, with the driving physics "
          "of the free original. You race against the ghosts of its record drives."),
    Entry("torcs", "TORCS", FREE, "A racing simulation for up to four players",
          "The Open Racing Car Simulator with 36 tracks and 13 cars. One to four players on one screen, against each other and "
          "against up to seven computer drivers."),
    Entry("spaltzeit", "SPALTZEIT", FREE, "From Vietnam into the time of the dinosaurs",
          "A shooter with a story of its own: 1968 a helicopter falls through a rift in time. Prologue and nine chapters. "
          "Contains drastic violence."),
    Entry("saturn", "Sega Saturn", SYSTEM, "Your Saturn discs on the Dreamcast",
          "An emulator with a recompiler for both processors, pictures by the PowerVR with filters, saved states and three layouts for "
          "the buttons. It needs no BIOS. Put the image of your own Saturn disc on the disc, or make a disc without a game and swap it "
          "for a CD of the Saturn. Not every game runs, and large 3D games run slower than on the Saturn.",
          0, "Image of your Saturn disc: CUE with BIN, CCD with IMG, or ISO", bare=True,
          alone="No game: open the lid and put in a CD of the Saturn", files="*.cue *.ccd *.iso *.img *.bin"),
    Entry("neogeo", "Neo Geo", SYSTEM, "Neo Geo CD and cartridges on the Dreamcast",
          "An emulator with a recompiler, for discs of the Neo Geo CD and for cartridges, with pictures by the PowerVR and the music of the discs. It needs no BIOS. "
          "Put one game or a folder full of them on the disc: with several there is a menu. Or make a disc without a game and swap it for a CD of the Neo Geo. "
          "Cartridges with a chip for protection do not run. Games themselves do not come along.",
          0, "Folder with your games: .neo, .zip or ROM sets, and CUE, CCD or ISO of discs", "Games", bare=True,
          alone="No game: open the lid and put in a CD of the Neo Geo"),
    Entry("pcecd", "PC Engine CD", SYSTEM, "CDs and HuCards of the PC Engine and TurboGrafx-16",
          "An emulator with a recompiler, for CD-ROM², Super CD-ROM², Arcade Card, HuCards and the SuperGrafx. It needs no BIOS and no System Card. "
          "Put one game or many on a disc: with several there is a menu, and the CD can be swapped while the game runs. "
          "Or make a disc without a game and swap it for a CD of the PC Engine. With saved states. Games themselves do not come along.",
          0, "Folder with your games: CDs as CUE, CCD or ISO, HuCards as .pce, .sgx or .zip", "Games", bare=True,
          alone="No game: open the lid and put in a CD of the PC Engine"),
    Entry("megadrive", "Mega Drive, Mega CD and 32X", SYSTEM, "Cartridges and discs of three consoles on the Dreamcast",
          "An emulator for cartridges of the Mega Drive and the 32X and for discs of the Mega CD and the CD 32X, with recompilers for all four "
          "processors. It needs no BIOS. Put one game or a folder full of them on the disc: with several there is a menu, and discs can be changed "
          "while playing. 32X games run with less power for their processors than on the console. Games themselves do not come along.",
          0, "Folder with your games: .md, .gen, .bin, .smd, .32x, .zip, or discs as .cue, .ccd, .iso", "Games"),
    Entry("cd32", "Amiga CD32", SYSTEM, "Amiga CDs and freeware on the Dreamcast",
          "An emulator with a recompiler for the processor and a free system in place of the Kickstart: no ROM of Commodore is needed. "
          "Put images of your own CD32 discs on the disc, games and demos for the Amiga 1200 as they are on Aminet, or WHDLoad installs, up to 999 of them. "
          "You can change the CD while a program runs, also for a real one, and save its state until you switch off. Not every program runs.",
          0, "Folder with CD images (CUE, CCD, ISO), archives (.lha, .zip) or an Amiga program", "CDs", bare=True,
          alone="No image: open the lid and put in a CD of the CD32"),
    Entry("playstation", "PlayStation", SYSTEM, "Your PlayStation discs and homebrew on the Dreamcast",
          "An emulator with a recompiler, pictures by the PowerVR and sound by the AICA. It needs no BIOS: OpenBIOS comes along. Put one disc or a "
          "folder full of discs and homebrew programs on the disc: with several there is a list, and games with several discs can be changed "
          "while they run. A disc without a game takes CDs of the PlayStation. Not every game runs, and not every one at full speed.",
          0, "Images of your PlayStation discs (CUE, CCD, ISO) or homebrew (PS-X EXE), also a whole folder", "Discs", bare=True,
          alone="No game: open the lid and put in a CD of the PlayStation", files="*.cue *.ccd *.iso *.img *.bin *.exe *.zip", folders=True),
    Entry("nintendont", "Nintendon't", SYSTEM, "Homebrew for the N64 on the Dreamcast",
          "An emulator with a recompiler for the processor and pictures by the PowerVR. Put one game or a folder full of them on the disc: "
          "with several there is a menu. Not every game runs, and not every one at full speed: pictures are left out first, then it gets slower. "
          "Games themselves do not come along.",
          0, "Folder with your games for the N64: .z64, .n64, .v64 or .zip", "Games"),
    Entry("purereality", "PureReality", SYSTEM, "A day in a level of your own Unreal Engine 4 game",
          "Walk through a level of your own game: talk, work, shop, search drawers, catch crates in time and spar, by day and night. The people, their "
          "texts and the music belong to PureReality; the story and the rules of the game do not come along. Needs a game that is not encrypted, "
          "with the Unreal Engine 4.12 to 4.27, and grown people in it. Many games are encrypted, and not every level fits.",
          0, "Folder of a game with the Unreal Engine 4 (its .pak files in it)", "Levels"),
    Entry("jaguar", "Atari Jaguar", SYSTEM, "Homebrew and CDs for the Jaguar on the Dreamcast",
          "An emulator for modules, programs and Jaguar CDs, with recompilers for all three processors. It needs no BIOS and no other "
          "program of Atari. Several on one disc begin with a menu, and CDs can be changed while a game runs. Many small programs reach full "
          "speed, large 3D scenes do not. Games themselves do not come along.",
          0, "Folder with your files for the Jaguar: .j64, .jag, .rom, .bin, .cof, .abs, .zip, CDs as .cue or .cdi", "Games"),
    Entry("threedo", "3DO", SYSTEM, "Homebrew, demos and your own discs of the 3DO",
          "An emulator with recompilers for the processor and the sound chip. It needs no BIOS and no firmware. Put one disc or a folder full "
          "of them on the disc: with several there is a menu, and games of more than one disc are changed there or by opening the lid. Many games "
          "keep full speed, heavy ones run slower. For non-commercial use only. Games themselves do not come along.",
          0, "Folder with your discs of the 3DO: .iso, .bin, .img or .zip", "Games"),
    Entry("browser", "Web browser", SYSTEM, "Web pages and YouTube on the Dreamcast",
          "NetSurf with an interface for joypad, mouse and keyboard, with JavaScript, films and an ad blocker. "
          "Needs a broadband or LAN adapter."),
    Entry("qrx", "QRX OS One", SYSTEM, "A desktop for programs of Windows, AmigaOS and Linux",
          "Runs many programs for Windows (32 bit, also with DirectX, OpenGL and Glide) and AmigaOS 3.x (68k, also with MUI and ReAction), and simple ones for Linux. "
          "With windows, a start menu, a terminal, sound and network, for joypad, mouse and keyboard. "
          "Put your own programs on the disc: files, folders, .zip or .lha. "
          "DOS, 16-bit Windows and Amiga games that use the chips directly do not run, Windows programs have no network, and 16 MB of memory set a limit."),
)


def entries() -> list[Entry]:
    """the ones this copy of the program holds"""
    return [e for e in ENTRIES if e.key == "doom3" or os.path.isfile(os.path.join(RESOURCES, e.key, "IP.BIN"))]
