#!/usr/bin/env python3
"""shots.py PILOT.elf OUTDIR: plays the village by itself in Flycast, takes the pictures and prints what the console says.

FLYCAST names the emulator (default ../../../scripts/flycast-flatpak.sh). Needs Xvfb and Pillow. (c) 2026 Pascal Papara. GPL v3."""
import os
import subprocess
import sys
import tempfile
import time

from PIL import ImageGrab

here = os.path.dirname(os.path.abspath(__file__))
elf, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
os.makedirs(out, exist_ok=True)
display, home = f":{100 + os.getpid() % 900}", tempfile.mkdtemp()
env = dict(os.environ, DISPLAY=display, HOME=home, XDG_CONFIG_HOME=home + "/c", XDG_DATA_HOME=home + "/d", XDG_RUNTIME_DIR=home, SDL_VIDEODRIVER="x11", SDL_AUDIODRIVER="dummy", LIBGL_ALWAYS_SOFTWARE="1")
env.pop("WAYLAND_DISPLAY", None)
os.makedirs(home + "/c")
os.makedirs(home + "/d")
screen = subprocess.Popen(["Xvfb", display, "-screen", "0", "640x480x24"], stderr=subprocess.DEVNULL)
time.sleep(1)
log = os.path.join(out, "console.log")
flycast = subprocess.Popen([os.environ.get("FLYCAST", os.path.join(here, "../../../scripts/flycast-flatpak.sh")), "-config",
                            "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:pvr.rend=0,audio:backend=null,window:width=640,window:height=480,window:fullscreen=yes", elf],
                           env=env, stdout=open(log, "w"), stderr=subprocess.STDOUT)
taken, end, ok = set(), time.time() + float(os.environ.get("SHOTS_TIMEOUT", 110)), False
try:
    while time.time() < end and flycast.poll() is None and not ok:
        time.sleep(.1)
        text = open(log, errors="replace").read()
        ok = "[pr] done" in text
        if "[pr] error" in text:
            break
        names = [line[7:].strip() for line in text.splitlines()[:-1] if line.startswith("[shot] ") and line[7:].strip()]
        if names and names[-1] not in taken:
            time.sleep(.3)
            ImageGrab.grab(xdisplay=display).save(os.path.join(out, names[-1] + ".png"))
            taken.add(names[-1])
finally:
    flycast.terminate()
    try:
        flycast.wait(5)
    except subprocess.TimeoutExpired:
        flycast.kill()
    screen.terminate()
text = open(log, errors="replace").read()
print("\n".join(line for line in text.splitlines() if line.startswith(("[pr]", "[say]", "[shot]", "PR "))) or text[-1500:])
sys.exit(not ok)
