#!/usr/bin/env python3
"""makemod.py OUT.mod: a small four-channel ProTracker tune of our own, as something to play on the disc"""
import struct
import sys

sq = bytes([64] * 16 + [192] * 16)                                  # square, 32 bytes a wave
tri = bytes((abs((i * 8 + 64) % 256 - 128) - 64) & 255 for i in range(32))
seed, drum = 1, bytearray()
for i in range(2048):
    seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
    drum.append(int(((seed >> 16) % 128 - 64) * (1 - i / 2048) ** 3) & 255)
samples = [(b'lead', sq * 16, 34, True), (b'bass', tri * 16, 60, True), (b'drum', bytes(drum), 40, False)]
P = dict(zip('C1 D1 E1 F1 G1 A1 B1 C2 D2 E2 F2 G2 A2 B2 C3 D3 E3 F3 G3 A3 B3'.split(),
             [856, 762, 678, 640, 570, 508, 453, 428, 381, 339, 320, 285, 254, 226, 214, 190, 170, 160, 143, 127, 113]))


def pattern(chords, tune):
    rows = [[(0, 0, 0)] * 4 for _ in range(64)]
    for r in range(64):
        c = chords[r // 16]
        if r % 4 == 0:
            rows[r][1] = (P[c[0]], 2, 0)
        if r % 2 == 0:
            rows[r][2] = (P[c[1 + r // 2 % 3]], 1, 0xC0C)           # quiet arpeggio
        if r % 8 == 4:
            rows[r][3] = (P['C3'], 3, 0)
        n = tune[r // 4]
        if r % 4 == 0 and n:
            rows[r][0] = (P[n], 1, 0xC1C)
    rows[0][3] = (0, 0, 0xF06)
    return b''.join(struct.pack('>HH', (s & 0xF0) << 8 | p, (s & 15) << 12 | e) for row in rows for p, s, e in row)


C, G, A, F = ('C1', 'C2', 'E2', 'G2'), ('G1', 'B1', 'D2', 'G2'), ('A1', 'A1', 'C2', 'E2'), ('F1', 'A1', 'C2', 'F2')
pats = [pattern((C, G, A, F), [n if n != '-' else None for n in 'E3 - G3 E3 D3 - G2 - C3 - E3 C3 A2 - C3 -'.split()]),
        pattern((A, F, C, G), [n if n != '-' else None for n in 'A3 - G3 E3 F3 - E3 C3 G3 E3 C3 E3 D3 - G3 -'.split()])]
order = [0, 1, 0, 1]
out = b'QRX tune'.ljust(20, b'\0')
for i in range(31):
    if i < len(samples):
        n, d, v, loop = samples[i]
        out += n.ljust(22, b'\0') + struct.pack('>HBBHH', len(d) // 2, 0, v, 0, len(d) // 2 if loop else 1)
    else:
        out += bytes(22) + struct.pack('>HBBHH', 0, 0, 0, 0, 1)
out += bytes([len(order), 127]) + bytes(order).ljust(128, b'\0') + b'M.K.' + b''.join(pats) + b''.join(s[1] for s in samples)
open(sys.argv[1], 'wb').write(out)
