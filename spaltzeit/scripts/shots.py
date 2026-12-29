#!/usr/bin/env python3
"""Startet ein Programm in Flycast und fotografiert jede Ansicht der Rundreise.

    spaltzeit/scripts/shots.py build/spaltzeit/tour1.elf bilder/ [Ansicht ...]

FLYCAST nennt den Emulator (Standard scripts/flycast-flatpak.sh). Braucht Xvfb
und Pillow. Der Lauf endet, sobald alle Ansichten da sind.
"""
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import ImageGrab

root = Path(__file__).resolve().parents[2]
image, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2])
wanted = set(sys.argv[3:]) or {"titel", "wrack", "strand", "dschungel", "rudel", "see", "anhoehe", "jaeger", "spalt",
                                "whitlock", "ruiz", "gewehr", "zielen", "feder", "zahn", "hals", "geschichte", "gefallen", "trupp", "marsch",
                                "dorf", "abwehr", "napalm", "flucht", "rueckblick", "falle", "draht", "mine", "brand", "lichtung",
                                "flug1", "flug2", "flug3", "treffer", "absturz", "feind", "feind2", "griff", "griff2", "gesichter", "gesichter2", "gesichter3", "dale", "miller", "kowalski"}
out.mkdir(parents=True, exist_ok=True)
display = f":{90 + os.getpid() % 900}"
home = tempfile.mkdtemp()
env = dict(os.environ, DISPLAY=display, HOME=home, XDG_CONFIG_HOME=home + "/c", XDG_DATA_HOME=home + "/d", XDG_RUNTIME_DIR=home,
           SDL_VIDEODRIVER="x11", SDL_AUDIODRIVER="dummy", LIBGL_ALWAYS_SOFTWARE="1")
env.pop("WAYLAND_DISPLAY", None)
for d in "cd":
    os.makedirs(f"{home}/{d}", exist_ok=True)
xvfb = subprocess.Popen(["Xvfb", display, "-screen", "0", "640x480x24"], stderr=subprocess.DEVNULL)
time.sleep(1)
log = open(out / "flycast.log", "w+")
emulator = subprocess.Popen(
    [os.environ.get("FLYCAST", str(root / "scripts/flycast-flatpak.sh")), "-config",
     "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:pvr.rend=0,audio:backend=null,window:width=640,window:height=480,window:fullscreen=yes",
     str(image)], env=env, stdout=log, stderr=subprocess.STDOUT)
done, limit = set(), time.time() + float(os.environ.get("SHOTS_TIMEOUT", 100))
try:
    while wanted - done and time.time() < limit and emulator.poll() is None:
        time.sleep(.15)
        text = open(out / "flycast.log", errors="replace").read()
        names = re.findall(r"\[tour\] bereit (\w+)", text)
        if len(names) > len(set(names)) + 2:      # Rundreise vorbei, es kommt nichts Neues
            break
        if names and names[-1] in wanted - done:
            time.sleep(.35)
            ImageGrab.grab(xdisplay=display).save(out / f"{names[-1]}.png")
            done.add(names[-1])
finally:
    emulator.terminate()
    try:
        emulator.wait(5)
    except subprocess.TimeoutExpired:
        emulator.kill()
    xvfb.terminate()
text = open(out / "flycast.log", errors="replace").read()
print("\n".join(l for l in text.splitlines() if "[tour]" in l and "cpu_us" in l or "[spaltzeit]" in l))
if wanted - done:
    print("Es fehlen:", *sorted(wanted - done), "\n", text[-1500:])
    sys.exit(1)
