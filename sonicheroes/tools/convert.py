#!/usr/bin/env python3
"""Turns the files of your own copy of Sonic Heroes for the PC into files for the Dreamcast.

  convert.py GAME OUTPUT [--levels s01,s02] [--limit 256] [--no-music] [--no-sounds] [--no-films] [--language e]

GAME: the installer of the demo (heroes_trial.exe), or the folder of the game, demo or full version. Nothing in it is run.
What comes out holds data of Sega and is only for yourself: do not pass it on. The formats are described in shdata/.
(c) 2026 Pascal Papara, GPL v3."""
import argparse
import concurrent.futures
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "../../racekit/tools")]
from shdata import archive, convert  # noqa: E402


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("game")
    a.add_argument("output")
    a.add_argument("--levels", help="such as s01,s02; without it all that are there")
    a.add_argument("--limit", type=int, default=256, choices=(32, 64, 128, 256), help="longest side of a picture")
    a.add_argument("--no-music", action="store_true")
    a.add_argument("--no-sounds", action="store_true")
    a.add_argument("--no-films", action="store_true", help="films take about 18 MB a minute and need FFmpeg")
    a.add_argument("--language", default="e", choices=tuple("efgisjk"), help="of menus and voices: e(nglish), f(rench), g(erman), i(talian), s(panish), j(apanese), k(orean), where the game has them")
    o = a.parse_args()
    files = archive.Files(o.game)
    have, want = convert.levels(files), o.levels.lower().split(",") if o.levels else None
    if want and set(want) - set(have):
        a.error("no such level: " + ", ".join(sorted(set(want) - set(have))) + "; there are " + ", ".join(have))
    os.makedirs(o.output, exist_ok=True)
    with concurrent.futures.ProcessPoolExecutor(min(os.cpu_count() or 1, 8)) as pool:
        for name, data in convert.convert(files, want, pool, o.limit, line=lambda t: print(t, flush=True), bgm=not o.no_music, sfx=not o.no_sounds, language=o.language, films=not o.no_films):
            with open(os.path.join(o.output, name), "wb") as f:
                f.write(data)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, struct.error, StopIteration) as e:
        sys.exit(f"Cannot convert this game: {e}")
