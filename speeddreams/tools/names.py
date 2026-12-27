#!/usr/bin/env python3
"""usage: names.py IN OUT     the TORCS port's menu, with the name and the thanks of Speed Dreams.

The menu itself stays one file for both games. (c) 2026 Pascal Papara, GPL v3"""
import re
import sys

ABOUT = """        "Speed Dreams 2.3.0", "vom Speed-Dreams-Team  (speed-dreams.net),", "aus TORCS von Eric Espié, Christophe Guionneau und anderen", "",
        "Strecken, Autos, Bilder und Musik: Freie Kunst Lizenz", "(artlibre.org) und GPL, von den Leuten, die in den", "Dateien jeder Strecke und jedes Autos stehen.", "Kollisionen: SOLID 2.0, Gino van den Bergen.", "",
        "Dreamcast-Fassung 2026: Pascal Papara, mit KallistiOS.", "Freie Software: GPL. Den Quelltext gibt es bei", "github.com/phoenixkonsole/dreamcast" }, {
        "Speed Dreams 2.3.0", "by the Speed Dreams team  (speed-dreams.net),", "from TORCS by Eric Espié, Christophe Guionneau and others", "",
        "Tracks, cars, pictures and music: Free Art License", "(artlibre.org) and GPL, by the people named in the", "files of each track and car.", "Collisions: SOLID 2.0 by Gino van den Bergen.", "",
        "Dreamcast version 2026: Pascal Papara, with KallistiOS.", "Free software: GPL. The source is at", "github.com/phoenixkonsole/dreamcast" } };"""
with open(sys.argv[1], encoding="utf-8") as f:
    s = f.read()
if sys.argv[1].endswith("dc_main.cpp"):
    s, n = re.subn(r'        "The Open Racing Car Simulator.*?\} \};', lambda m: ABOUT, s, flags=re.S)
    if n != 1:
        sys.exit("dc_main.cpp has changed: no about text")
    s = s.replace('"TORCS.S"', '"SPEEDDRM.S"').replace('"TCS1"', '"SDR1"')
    head, rest = s.split("\n", 1)
    s = head + "\n" + "\n".join(x if x.lstrip().startswith("#include") else x.replace("TORCS", "Speed Dreams") if '"' in x and "from TORCS" not in x and "aus TORCS" not in x else x
                                for x in rest.split("\n"))
else:                                                       # the places of the test ride: this game has fewer tracks
    s = s.replace("opt.track = stops[at].track;", "opt.track = stops[at].track % base.ntrack;").replace("opt.track = 29;", "opt.track = 14;")
with open(sys.argv[2], "w", encoding="utf-8") as f:
    f.write(s)
