#!/usr/bin/env python3
"""Serious Sam: The First Encounter for the Dreamcast: the data of your own
copy to the data folder of the disc.

  tools/sedc/convert.py GAME_FOLDER OUT [--levels NAME ...] [--texture 256] [--rate 16000]

The result contains data of the game: keep it to yourself."""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sedc.convert import convert  # noqa: E402


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("game")
    p.add_argument("out")
    p.add_argument("--levels", nargs="*")
    p.add_argument("--texture", type=int, default=256, help="largest side of a texture (default 256)")
    p.add_argument("--rate", type=int, default=16000, help="samples per second of the sounds")
    a = p.parse_args()

    def show(i, n, name):
        if i % 100 == 0 or i == n:
            print(f"{i}/{n} {name}", flush=True)
    r = convert(a.game, a.out, a.levels, a.texture, a.rate, show)
    print(f"{r['files']} files, {r['bytes'] >> 20} MB, levels: {', '.join(r['levels']) or 'none'}")
    for problem in r["problems"]:
        print("not converted:", problem)
    return 0


if __name__ == "__main__":
    sys.exit(main())
