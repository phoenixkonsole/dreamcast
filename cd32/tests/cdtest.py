#!/usr/bin/env python3
"""cdtest.py FOLDER: two CDs for the CD32 with cdtest.c, a name and music of their own, ONE.cue and TWO.cue: for the host, and
for the creator with --cd32. ONE has 440 Hz on track 2, TWO 660.
TONE.iso plays with Paula, see tone.c; INPUT.iso says what it sees of pad, mouse and keyboard. Needs m68k-linux-gnu-gcc."""
import math
import os
import struct
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, "..", "..", "tools", "gdicreator"))
from creator import cd32, image  # noqa: E402


def program(source):
    with tempfile.TemporaryDirectory() as t:
        elf, raw = os.path.join(t, "a"), os.path.join(t, "b")
        subprocess.run(["m68k-linux-gnu-gcc", "-m68020", "-mpcrel", "-Os", "-fno-toplevel-reorder", "-fno-builtin", "-ffreestanding", "-nostdlib", "-fno-pie", "-no-pie", "-Wl,-Ttext=0,-z,norelro,--build-id=none,-N",
                        "-o", elf, os.path.join(here, source)], check=True, stderr=subprocess.DEVNULL)
        subprocess.run(["m68k-linux-gnu-objcopy", "-O", "binary", "--set-section-flags", ".bss=alloc,load,contents", elf, raw], check=True, stderr=subprocess.DEVNULL)
        data = open(raw, "rb").read()
    data += bytes(-len(data) % 4)
    return cd32.HUNK + struct.pack(">7I", 0, 1, 0, 0, len(data) // 4, 0x3E9, len(data) // 4) + data + struct.pack(">I", 0x3F2)


def main(folder):
    os.makedirs(folder, exist_ok=True)
    code = program("cdtest.c")
    for name, tone in ("ONE", 440), ("TWO", 660):
        with open(os.path.join(folder, name + ".iso"), "wb") as f:
            image.Iso({"cdtest": code, "name": (name + "\n").encode(), "CD32.TM": b"-", "S/Startup-Sequence": b'NewShell "CON:0/0/640/250/CD" FROM S:go\n', "S/go": b"SYS:cdtest\n",
                       **cd32.system()}, 0, name).write(f)
        with open(os.path.join(folder, name + ".raw"), "wb") as f:
            f.write(b"".join(struct.pack("<hh", *[int(9000 * math.sin(2 * math.pi * tone * i / 44100))] * 2) for i in range(44100 * 12)))
        with open(os.path.join(folder, name + ".cue"), "w") as f:
            f.write(f'FILE "{name}.iso" BINARY\n TRACK 01 MODE1/2048\n  INDEX 01 00:00:00\nFILE "{name}.raw" BINARY\n TRACK 02 AUDIO\n  INDEX 00 00:00:00\n  INDEX 01 00:02:00\n')
    with open(os.path.join(folder, "INPUT.iso"), "wb") as f:
        image.Iso({"input": program("input.c"), "CD32.TM": b"-", "S/Startup-Sequence": b'NewShell "CON:0/0/640/250/IN" FROM S:go\n', "S/go": b"SYS:input\n", **cd32.system()}, 0, "INPUT").write(f)
    with open(os.path.join(folder, "TONE.iso"), "wb") as f:
        image.Iso({"tone": program("tone.c"), "CD32.TM": b"-", "S/Startup-Sequence": b"SYS:tone\n", **cd32.system()}, 0, "TONE").write(f)


main(sys.argv[1])
