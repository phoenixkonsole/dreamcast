#!/usr/bin/env python3
"""Turns the models of your own PC demo of Crazy Taxi 3 into files for the Dreamcast.

  convert.py DEMO OUTPUT [--banks 11,07] [--limit 128]

DEMO: the installer (.exe) or the folder of the unpacked demo. Nothing in it is run. What comes out holds
data of Sega and is only for yourself: do not pass it on. The formats are described in ctdata/convert.py.
(c) 2026 Pascal Papara, GPL v3."""
import argparse
import concurrent.futures
import os
import re
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "../../racekit/tools"), os.path.join(HERE, "../../jediknight/tools")]
from ctdata import convert  # noqa: E402


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("demo")
    a.add_argument("output")
    a.add_argument("--banks", default=",".join(convert.BANKS), help="numbers of the model files, or all")
    a.add_argument("--limit", type=int, default=64, choices=(16, 32, 64, 128, 256), help="longest side of a picture")
    o = a.parse_args()
    with tempfile.TemporaryDirectory() as room, concurrent.futures.ProcessPoolExecutor() as pool:
        media = os.path.join(o.demo, "media") if os.path.isdir(o.demo) else convert.unpack(o.demo, room)
        have = sorted(m[1] for m in (re.fullmatch(r"bank(\d+)\.mdl", n) for n in os.listdir(media)) if m)
        want = have if o.banks == "all" else o.banks.split(",")
        if set(want) - set(have):
            a.error("no such model file: " + ", ".join(sorted(set(want) - set(have))))

        def read(name):
            with open(os.path.join(media, name), "rb") as f:
                return f.read()
        os.makedirs(o.output, exist_ok=True)
        for name, data in convert.convert(read, want, o.limit, pool, line=lambda text: print(text, flush=True)).items():
            with open(os.path.join(o.output, name), "wb") as f:
                f.write(data)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as e:
        sys.exit(f"Cannot convert this demo: {e}")
