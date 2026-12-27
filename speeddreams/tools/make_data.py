#!/usr/bin/env python3
"""usage: make_data.py OUTPUT SPEED-DREAMS-FOLDER [MORE FOLDERS] [--only NAME,NAME | --base]     (--base: neither tracks nor cars)
The folders: the unpacked source archives of Speed Dreams 2.3.0, base and hq-cars-and-tracks. (c) 2026 Pascal Papara, GPL v3."""
import argparse

from sddata.convert import convert

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("output")
    p.add_argument("folders", nargs="+")
    p.add_argument("--only", type=lambda s: s.split(","))
    p.add_argument("--base", action="store_true")
    a = p.parse_args()
    convert(a.folders, a.output, a.only, a.base)
