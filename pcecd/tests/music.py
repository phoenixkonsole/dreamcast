"""music.py FOLDER: a CD of our own for tests. Its program plays track 3 (880 Hz) again and again, and a tone of the PSG (1398 Hz) with it.
Part of the PC Engine CD emulator for the Dreamcast, GPL v3 or later."""
import array, math, os, sys
out = sys.argv[1]; os.makedirs(out, exist_ok=True)


def tone(hz, seconds):
    a = array.array("h")
    for i in range(44100 * seconds):
        a.extend([int(9000 * math.sin(2 * math.pi * hz * i / 44100))] * 2)
    return a.tobytes()


def put(at, v):                                 # LDA #v, STA at
    return bytes((0xA9, v, 0x8D, at & 255, at >> 8))


# the ports are at 0000, the memory at 2000
psg = put(0x800, 0) + put(0x801, 0xFF) + put(0x804, 0) + b"".join(put(0x806, 31 if i < 16 else 0) for i in range(32)) \
    + put(0x802, 80) + put(0x803, 0) + put(0x805, 0xFF) + put(0x804, 0x9F)
play = put(0x20F8, 3) + put(0x20F9, 0) + put(0x20FA, 0) + put(0x20FB, 0x80) + put(0x20FC, 0) + put(0x20FF, 0xC1) + bytes((0x20, 0x12, 0xE0))
program = play + psg + bytes((0x80, 0xFE))      # BRA to itself
head = bytearray(2048)
head[0:8] = bytes((0, 0, 2, 1, 0x00, 0x40, 0x00, 0x40)); head[8:13] = bytes((0, 1, 2, 3, 4)); head[13] = 0x60
head[0x20:0x37] = b"PC Engine CD-ROM SYSTEM"; head[0x6A:0x7A] = b"MUSIC TEST      "
data = bytes(2048) + bytes(head) + program.ljust(2048, b"\0") + bytes(2048 * 300)
music = [tone(440, 5), tone(880, 6)]
with open(os.path.join(out, "Music Test 1.bin"), "wb") as f:
    f.write(music[0])
with open(os.path.join(out, "Music Test 2.iso"), "wb") as f:
    f.write(data)
with open(os.path.join(out, "Music Test 3.bin"), "wb") as f:
    f.write(music[1])
with open(os.path.join(out, "Music Test.cue"), "w") as f:
    f.write('FILE "Music Test 1.bin" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\nFILE "Music Test 2.iso" BINARY\n  TRACK 02 MODE1/2048\n    PREGAP 00:02:00\n    INDEX 01 00:00:00\n'
            'FILE "Music Test 3.bin" BINARY\n  TRACK 03 AUDIO\n    PREGAP 00:02:00\n    INDEX 01 00:00:00\n')
