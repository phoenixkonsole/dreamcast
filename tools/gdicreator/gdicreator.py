#!/usr/bin/env python3
"""Doom 3 Dreamcast Image Creator - (c) 2026 Pascal Papara, GPL v3

    gdicreator.py                                   window
    gdicreator.py GAMEDATA OUTPUT [--gdi] [--cdi]   command line
"""
import argparse
import multiprocessing
import sys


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
    from creator import COPYRIGHT, VERSION, build
    from creator.lang import tr
    first = argparse.ArgumentParser(add_help=False)     # the help needs the language already
    first.add_argument("--lang", choices=lang.NAMES)
    chosen = first.parse_known_args()[0].lang
    if chosen:
        lang.use(chosen)
    for stream in (sys.stdout, sys.stderr):
        if stream:
            stream.reconfigure(errors="replace")        # Windows consoles without Unicode
    p = argparse.ArgumentParser(description=f"Doom 3 Dreamcast Image Creator {VERSION}  {COPYRIGHT}")
    p.add_argument("gamedata", help=tr("folder with pak000.pk4, demo00.pk4 or tdm_base01.pk4"))
    p.add_argument("output", help=tr("output folder"))
    p.add_argument("--gdi", action="store_true", help=tr("for emulators and optical drive emulators"))
    p.add_argument("--cdi", action="store_true", help=tr("for burning to a CD-R"))
    p.add_argument("--tracks", action="store_true", help=tr("CD tracks for cdrecord/wodim"))
    p.add_argument("--maps", type=lambda v: v.split(","), help=tr("only these maps, separated by commas"))
    p.add_argument("--mission", action="append", default=[], metavar="FILE",
                   help=tr("file with a mission of The Dark Mod, can be repeated"))
    p.add_argument("--keep", action="store_true", help=tr("keep intermediate files"))
    p.add_argument("--lang", choices=lang.NAMES, help=tr("language of the messages"))
    a = p.parse_args()
    formats = [f for f in build.FORMATS if getattr(a, f)] or ["gdi", "cdi"]
    last = [None]

    def progress(part, text):
        if text != last[0]:
            last[0] = text
            print(f"[{part:4.0%}] {text}", file=sys.stderr, flush=True)
    try:
        for path in build.build(a.gamedata, a.output, formats, a.maps, a.keep, progress,
                                line=lambda s: print(s, file=sys.stderr), missions=a.mission):
            print(path)
    except (build.DataError, OSError) as e:
        sys.exit(str(e))


if __name__ == "__main__":
    multiprocessing.freeze_support()
    # as on Windows and macOS: copies of a process that has used WebAssembly hang
    multiprocessing.set_start_method("spawn")
    main()
