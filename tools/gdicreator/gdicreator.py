#!/usr/bin/env python3
"""Doom 3 Dreamcast Image Creator - (c) 2026 Pascal Papara, GPL v3

    gdicreator.py                                   window
    gdicreator.py GAMEDATA OUTPUT [--gdi] [--cdi]   command line
"""
import argparse
import multiprocessing
import sys


def main():
    if len(sys.argv) == 1:
        from creator.gui import App
        App().mainloop()
        return
    if sys.argv[1:] == ["--selftest"]:
        from creator import selftest
        selftest.run()
        return
    from creator import COPYRIGHT, VERSION, build
    p = argparse.ArgumentParser(description=f"Doom 3 Dreamcast Image Creator {VERSION}  {COPYRIGHT}")
    p.add_argument("gamedata", help="Ordner mit pak000.pk4 oder demo00.pk4")
    p.add_argument("output", help="Zielordner")
    p.add_argument("--gdi", action="store_true", help="Emulatoren und Laufwerksersatz")
    p.add_argument("--cdi", action="store_true", help="zum Brennen auf CD-R")
    p.add_argument("--tracks", action="store_true", help="CD-Tracks für cdrecord/wodim")
    p.add_argument("--maps", type=lambda v: v.split(","), help="nur diese Karten, durch Komma getrennt")
    p.add_argument("--keep", action="store_true", help="Zwischendateien behalten")
    a = p.parse_args()
    formats = [f for f in build.FORMATS if getattr(a, f)] or ["gdi", "cdi"]
    last = [None]

    def progress(part, text):
        if text != last[0]:
            last[0] = text
            print(f"[{part:4.0%}] {text}", file=sys.stderr, flush=True)
    try:
        for path in build.build(a.gamedata, a.output, formats, a.maps, a.keep, progress,
                                line=lambda s: print(s, file=sys.stderr)):
            print(path)
    except (build.DataError, OSError) as e:
        sys.exit(str(e))


if __name__ == "__main__":
    multiprocessing.freeze_support()
    main()
