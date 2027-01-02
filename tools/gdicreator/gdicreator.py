#!/usr/bin/env python3
"""Doom 3 Dreamcast Image Creator - (c) 2026 Pascal Papara, GPL v3

    gdicreator.py                                   window
    gdicreator.py GAMEDATA OUTPUT [--gdi] [--cdi]   command line
    gdicreator.py --browser FOLDER [--gdi] [--cdi]  disc with the web browser
    gdicreator.py --qrx FOLDER [--windows PATH] [--amiga PATH] [--linux PATH] [--gdi] [--cdi]
                                                    disc with QRX OS One and these programs
    gdicreator.py --avp FOLDER [DEMOS] [--gdi] [--cdi]
    gdicreator.py --crazytaxi3 FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --descent3 FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --et FOLDER [GAME] [--gdi] [--cdi]
    gdicreator.py --jk2 FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --ja FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --kingpin FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --mohaa FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --quake2 FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --racer FOLDER [GAME] [--gdi] [--cdi]
    gdicreator.py --renegade FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --rtcw FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --spearhead FOLDER [DEMO] [--gdi] [--cdi]
    gdicreator.py --speeddreams FOLDER [GAME] [--gdi] [--cdi]
                                                    disc with the free demo of this game (et, racer, speeddreams: the free game)
    gdicreator.py --dullsville FOLDER [--gdi] [--cdi]
    gdicreator.py --spaltzeit FOLDER [--gdi] [--cdi]
    gdicreator.py --stuntrally FOLDER [--gdi] [--cdi]
    gdicreator.py --torcs FOLDER [--gdi] [--cdi]
                                                    disc with this free game
    gdicreator.py --cromag FOLDER [GAME] [--gdi] [--cdi]
                                                    disc with this free game, which is downloaded
    gdicreator.py --redline FOLDER [TRACKS] [--gdi] [--cdi]
    gdicreator.py [DEMO] --sodium FOLDER [--gdi] [--cdi]
                                                    the same, with tracks and cars of two free demos or of a folder or .zip of yours;
                                                    --without-demos: neither
    gdicreator.py [IMAGE] --saturn FOLDER [--gdi] [--cdi]
                                                    Saturn emulator with the game of this image (.cue, .ccd, .iso);
                                                    without IMAGE for the Saturn's own CDs
    gdicreator.py [GAMES] --pcecd FOLDER [--maps TITLES] [--gdi] [--cdi]
                                                    PC Engine emulator with this CD (.cue, .ccd, .iso), this HuCard
                                                    (.pce, .sgx, .zip) or a folder full of both; without GAMES for the
                                                    console's own CDs
    gdicreator.py GAMES --megadrive FOLDER [--maps TITLES] [--gdi] [--cdi]
                                                    emulator of Mega Drive, Mega CD and 32X with this game (.md, .gen, .bin, .smd,
                                                    .32x, .zip, .cue, .ccd, .iso) or a folder full of them
    gdicreator.py [CDS] --cd32 FOLDER [--maps TITLES] [--gdi] [--cdi]
                                                    Amiga CD32 emulator with this CD image (.cue, .ccd, .iso), Aminet archive (.lha, .zip)
                                                    or folder full of them; without CDS for the CD32's own CDs
    gdicreator.py ROMS --nintendont FOLDER [--maps TITLES] [--gdi] [--cdi]
                                                    N64 emulator with this ROM (.z64, .n64, .v64, .zip) or a folder full of them
    gdicreator.py FILES --ps2 FOLDER [--maps TITLES] [--films WHICH] [--gdi] [--cdi]
                                                    PS2 emulator with this program (.elf, .zip, .iso) or a folder full of them;
                                                    --films: own (the emulator plays them itself, this is normal),
                                                    short (cut out, for smaller images) or original (untouched image)
    gdicreator.py GAME --purereality FOLDER [--maps LEVEL] [--gdi] [--cdi]
                                                    a day in a level of your own game with the Unreal Engine 4
    gdicreator.py [GAMES] --neogeo FOLDER [--maps TITLES] [--gdi] [--cdi]
                                                    Neo Geo emulator with this game (.neo, .zip, .cue, .ccd, .iso) or a folder full of them;
                                                    without GAMES for the CDs of the Neo Geo CD
    gdicreator.py FILES --jaguar FOLDER [--maps TITLES] [--gdi] [--cdi]
                                                    Atari Jaguar emulator with this module, program or CD (.j64, .rom, .cof, .abs,
                                                    .cue, .cdi, .zip ...) or a folder full of them
    gdicreator.py --get-demo FOLDER                 the free demo as game data
    gdicreator.py --get-sam-demo FOLDER             the same with the demo of Serious Sam
    gdicreator.py --get-tdm FOLDER                  The Dark Mod 2.0 as game data
"""
import argparse
import importlib
import inspect
import multiprocessing
import sys

DEMOS, FREE = ("avp", "crazytaxi3", "descent3", "et", "ja", "jk2", "kingpin", "mohaa", "quake2", "racer", "renegade", "rtcw", "spearhead", "speeddreams"), ("dullsville", "redline", "sodium", "spaltzeit", "stuntrally", "torcs")
LOADED, IMAGES, ROMS, CDS = ("cromag",), ("saturn", "pcecd"), ("megadrive", "neogeo", "nintendont", "ps2", "purereality", "jaguar"), ("cd32",)


def main():
    from creator import lang
    lang.use(lang.system_language())
    if len(sys.argv) == 1:
        from creator.gui import App
        App().mainloop()
        return
    if sys.argv[1:] == ["--selftest"]:
        from creator import selftest
        selftest.run()
        return
    from creator import COPYRIGHT, VERSION, build, catalog, demo, games
    from creator.lang import tr
    first = argparse.ArgumentParser(add_help=False)     # the help needs the language already
    first.add_argument("--lang", choices=lang.NAMES)
    chosen = first.parse_known_args()[0].lang
    if chosen:
        lang.use(chosen)
    for stream in (sys.stdout, sys.stderr):
        if stream:
            stream.reconfigure(errors="replace")        # Windows consoles without Unicode
    names = {e.key: e.name for e in catalog.entries()}
    p = argparse.ArgumentParser(description=f"Doom 3 Dreamcast Image Creator {VERSION}  {COPYRIGHT}")
    p.add_argument("gamedata", nargs="?", help=tr("folder with pak000.pk4, demo00.pk4, tdm_base01.pk4 or the .gro files of Serious Sam"))
    p.add_argument("output", nargs="?", help=tr("output folder"))
    p.add_argument("--gdi", action="store_true", help=tr("for emulators and optical drive emulators"))
    p.add_argument("--cdi", action="store_true", help=tr("for burning to a CD-R"))
    p.add_argument("--tracks", action="store_true", help=tr("CD tracks for cdrecord/wodim"))
    p.add_argument("--maps", type=lambda v: v.split(","), help=tr("only these maps, separated by commas"))
    p.add_argument("--mission", action="append", default=[], metavar="FILE",
                   help=tr("file with a mission of The Dark Mod, can be repeated"))
    p.add_argument("--get-demo", metavar="FOLDER", help=tr("download the free Doom 3 demo to this folder"))
    p.add_argument("--get-sam-demo", metavar="FOLDER", help=tr("download the free Serious Sam demo to this folder"))
    p.add_argument("--get-tdm", metavar="FOLDER", help=tr("download The Dark Mod 2.0, a free game, to this folder"))
    p.add_argument("--browser", metavar="FOLDER", help=tr("make a disc with {} in this folder, no game data needed", "NetSurf"))
    p.add_argument("--homepage", default="", metavar="URL", help=tr("home page of the browser"))
    for key in DEMOS:
        p.add_argument("--" + key, metavar="FOLDER",
                       help=tr("make a disc with the free demo of {} in this folder; downloads the demo unless GAMEDATA is its folder", names[key]))
    for key in FREE:
        if key in names:
            text = "make a disc with {} in this folder; downloads two demos unless GAMEDATA is a folder with tracks and cars" \
                if key == "redline" else "make a disc with {} in this folder, no game data needed"
            p.add_argument("--" + key, metavar="FOLDER", help=tr(text, names[key]))
    for key in LOADED:
        if key in names:
            p.add_argument("--" + key, metavar="FOLDER", help=tr(
                "make a disc with {} in this folder; downloads the free game unless GAMEDATA is its folder", names[key]))
    for key in IMAGES:
        if key in names:
            p.add_argument("--" + key, metavar="FOLDER", help=tr(
                "make a disc with the {} emulator in this folder; GAMEDATA is the image of a disc, without it the console asks for one", names[key]))
    for key in ROMS:
        if key in names:
            p.add_argument("--" + key, metavar="FOLDER", help=tr(
                "make a disc with a day in a level of your own game in this folder; GAMEDATA is the game, --maps one level" if key == "purereality" else
                "make a disc with the emulator {} in this folder; GAMEDATA is a ROM or a folder with ROMs", names[key]))
    for key in CDS:
        if key in names:
            p.add_argument("--" + key, metavar="FOLDER", help=tr(
                "make a disc with the {} emulator in this folder; GAMEDATA is a CD image, an archive with an Amiga program or a folder with "
                "several, without it the console asks for a CD", names[key]))
    p.add_argument("--without-demos", action="store_true", help=tr("with {}: only what belongs to the game, no download", "--redline"))
    p.add_argument("--films", choices=["own", "short", "original"], default="own", help=tr("with {}: films of ISO images are played by the emulator itself (own), cut out (short) or left alone (original)", "--ps2"))
    p.add_argument("--qrx", metavar="FOLDER", help=tr("make a disc with {} in this folder, no game data needed", "QRX OS One"))
    for system in ("windows", "amiga", "linux"):
        p.add_argument("--" + system, action="append", default=[], metavar="PATH",
                       help=tr("program for the folder {} of the QRX disc: file, folder, .zip or .lha, can be repeated",
                               system.capitalize()))
    p.add_argument("--payload", action="append", default=[], metavar="PATH",
                   help=tr("program for the QRX disc, the creator finds the system"))
    p.add_argument("--startup", default="", metavar="COMMANDS",
                   help=tr("commands QRX OS One runs at the start, separated by semicolons"))
    p.add_argument("--accept-licence", action="store_true", help=tr("accept the licence of the download without asking"))
    p.add_argument("--keep", action="store_true", help=tr("keep intermediate files"))
    p.add_argument("--lang", choices=lang.NAMES, help=tr("language of the messages"))
    a = p.parse_args()
    single = next((key for key in DEMOS + FREE + LOADED + IMAGES + ROMS + CDS if getattr(a, key, None)), None)
    if not (a.get_demo or a.get_sam_demo or a.get_tdm or a.browser or a.qrx or single) and not (a.gamedata and a.output):
        p.error("GAMEDATA OUTPUT")
    formats = [f for f in build.FORMATS if getattr(a, f)] or ["gdi", "cdi"]
    last = [None]

    def progress(part, text):
        if text != last[0]:
            last[0] = text
            print(f"[{part:4.0%}] {text}", file=sys.stderr, flush=True)

    def accept(text):
        if a.accept_licence:
            return True
        print(text, flush=True)
        try:
            return input(tr("Accept this licence? (yes/no)") + " ").strip().lower() in ("y", "yes", "j", "ja")
        except EOFError:
            return False
    try:
        if a.get_demo:
            print(demo.fetch(a.get_demo, accept, progress, lambda s: print(s, file=sys.stderr)))
            return
        if a.get_sam_demo:
            from creator import sam
            print(sam.fetch(a.get_sam_demo, accept, progress, lambda s: print(s, file=sys.stderr)))
            return
        if a.get_tdm:
            from creator import tdm
            print(tdm.fetch(a.get_tdm, accept, progress, lambda s: print(s, file=sys.stderr)))
            return
        if a.browser:
            from creator import browser
            print(*browser.build(a.browser, formats, a.homepage, progress), sep="\n")
            return
        if single:
            module = importlib.import_module("creator." + single)
            more = {"accept": accept} if not a.without_demos and "accept" in inspect.signature(module.build).parameters else {}
            if single in ROMS + IMAGES + CDS:
                more["maps"] = a.maps
            if "films" in inspect.signature(module.build).parameters:
                more["films"] = a.films
            print(*module.build(a.gamedata or "", getattr(a, single), formats, progress=progress,
                                line=lambda s: print(s, file=sys.stderr), **more), sep="\n")
            return
        if a.qrx:
            from creator import qrx
            items = [(s, path) for s in qrx.SYSTEMS for path in getattr(a, s)] + [("", path) for path in a.payload]
            print(*qrx.build(a.qrx, formats, items, a.startup, progress, line=lambda s: print(s, file=sys.stderr)), sep="\n")
            return
        game, found = games.detect(a.gamedata)
        if game:
            print(*game.build(found, a.output, formats, a.maps, progress, lambda s: print(s, file=sys.stderr)), sep="\n")
            return
        for path in build.build(a.gamedata, a.output, formats, a.maps, a.keep, progress,
                                line=lambda s: print(s, file=sys.stderr), missions=a.mission):
            print(path)
    except build.Cancelled:
        sys.exit(tr("Cancelled"))
    except (build.DataError, OSError) as e:
        sys.exit(str(e))


if __name__ == "__main__":
    multiprocessing.freeze_support()
    # as on Windows and macOS: copies of a process that has used WebAssembly hang
    multiprocessing.set_start_method("spawn")
    main()
