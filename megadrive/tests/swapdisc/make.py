#!/usr/bin/env python3
"""make.py FOLDER: two discs with music, A and B, for testing the change of discs. (c) 2026 Pascal Papara, GPL v2 or later"""
import math, os, re, struct, subprocess, sys, tempfile, wave
here, out = os.path.dirname(os.path.abspath(__file__)), sys.argv[1]
os.makedirs(out, exist_ok=True)
with tempfile.TemporaryDirectory() as t:
    font = open(os.path.join(here, "../../sys/font.h")).read()
    font = font[font.index("{") + 1:font.rindex("}")]
    open(os.path.join(t, "font.inc"), "w").write("".join("\t.byte %s\n" % n for n in re.findall(r"\b\d+\b", re.sub(r"/\*.*?\*/", "", font, flags=re.S))))
    code = []
    for n, at in (("main", 0xFF0000), ("sub", 0x6000)):
        p = os.path.join(t, n)
        subprocess.check_call(["m68k-linux-gnu-gcc", "-m68000", "-nostdlib", "-I", t, "-Wl,-Ttext=%#x" % at, "-Wl,--build-id=none,-e,0", "-o", p, os.path.join(here, n + ".S")])
        subprocess.check_call(["m68k-linux-gnu-objcopy", "-O", "binary", "-j", ".text", p, p + ".bin"])
        code.append(open(p + ".bin", "rb").read())
main, sub = code
ip = main[0x600:].ljust(-(-(len(main) - 0x600) // 2048) * 2048, b"\0")
for n, tone in (("A", 440), ("B", 660)):
    head = bytearray(b"SEGADISCSYSTEM  ".ljust(0x200, b"\0"))
    head[0x30:0x40] = struct.pack(">4I", 0x800, len(ip), 0, 0)
    head[0x40:0x50] = struct.pack(">4I", 0x4000, len(sub), 0, 0)
    head[0x100:0x110], head[0x1F0:0x1F3] = b"SEGA MEGA DRIVE ", b"JUE"
    disc = (bytes(head) + main[:0x600].ljust(0x600, b"\0") + ip).ljust(0x4000, b"\0") + sub.ljust(0x4000, b"\0")
    disc += (b"DISC %s  " % n.encode()).ljust(2048, b"\0")
    disc = disc[:17 * 2048] if len(disc) >= 17 * 2048 else disc
    assert disc[16 * 2048:16 * 2048 + 4] == b"DISC"
    open(os.path.join(out, "swap_%s.iso" % n), "wb").write(disc.ljust(300 * 2048, b"\0"))
    with wave.open(os.path.join(out, "swap_%s.wav" % n), "wb") as w:
        w.setparams((2, 2, 44100, 0, "NONE", "")); s = [int(8000 * math.sin(2 * math.pi * tone * i / 44100)) for i in range(588 * 75 * 6)]
        w.writeframes(b"".join(struct.pack("<hh", v, v) for v in s))
    open(os.path.join(out, "swap_%s.cue" % n), "w").write('FILE "swap_%s.iso" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\nFILE "swap_%s.wav" WAVE\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n' % (n, n))
