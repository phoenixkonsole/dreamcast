#!/usr/bin/env python3
"""usage: credits.py TORCS-1.3.7
Writes ../CREDITS.md: who made the tracks, cars, wheels, pictures, sounds and the music, from the notes beside them."""
import os
import re
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import make_data as m  # noqa: E402


def text(path):
    r = []
    for b in open(path, "rb").read().splitlines():           # some notes change their letters from line to line
        try:
            r.append(b.decode("utf-8"))
        except UnicodeDecodeError:
            r.append(b.decode("latin-1"))
    return "\n".join(r)


def note(folder):
    for n in ("readme.txt", "README", "readme"):
        if os.path.isfile(f"{folder}/{n}"):
            t = text(f"{folder}/{n}")
            who = [re.sub(r"\s+", " ", re.sub(r"\(?\S+@\S+\)?|copyright|©|\(c\)|\ufffd", "", x, flags=re.I)).strip() for x in t.splitlines() if re.search(r"copyright|©", x, re.I)]
            who = [re.sub(r"Olaf Sa\S*ick", "Olaf Saßnick", w) for w in who]        # broken in some notes
            return who, "free art" in t.lower()
    return [], False


root = sys.argv[1]
out = ["# TORCS für Dreamcast: Urheber / credits", "",
       "The Open Racing Car Simulator 1.3.7, <https://torcs.org>. Programm / program: GPL v2 or later,", "Eric Espié, Christophe Guionneau, Bernhard Wymann, Christos Dimitrakakis, Rémi Coulom and others.",
       "SOLID 2.0: Gino van den Bergen (LGPL v2). Expat 2.6.4: Expat maintainers (MIT).", "Quelltext / source: <https://github.com/phoenixkonsole/dreamcast>, `torcs` and `engine/torcs`.", "",
       "Strecken, Autos und Räder sind freie Kunst unter der **Free Art License** (Licence Art Libre), <https://artlibre.org>:",
       "Man darf sie kopieren, verbreiten und verändern. Hier sind sie verändert: Texturen verkleinert und gepackt, Modelle vereinfacht,",
       "Dateien umgewandelt (Pascal Papara, 2026). Die Originale stehen auf torcs.org.", "",
       "Tracks, cars and wheels are free art under the **Free Art License**: you may copy, distribute and change them. They are changed here:",
       "textures made smaller and packed, models made simpler, files converted (Pascal Papara, 2026). The originals are at torcs.org.", ""]
bad = []
for title, group in (("Strecken / tracks", [(n, m.track_folder(root, n)) for c in m.TRACKS.values() for n in c]),
                     ("Autos / cars", [(n, f"{root}/data/cars/models/{n}") for n in m.CARS]),
                     ("Räder / wheels", [(n, f"{root}/data/cars/wheels/{n}") for n in sorted(os.listdir(f"{root}/data/cars/wheels")) if os.path.isdir(f"{root}/data/cars/wheels/{n}") and n != "CVS"])):
    out += [f"## {title}", ""]
    for n, folder in group:
        who, free = note(folder)
        if not free or not who:
            bad.append((n, who, free))
        out.append(f"- `{n}`: {'; '.join(who)}")
    out.append("")
with open(os.path.join(here, "../CREDITS.md"), "w", encoding="utf-8") as f:
    f.write("\n".join(out))
print("without a clear note:", bad)
