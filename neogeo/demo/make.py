#!/usr/bin/env python3
"""Sea Patrol: draws the pictures, writes the sounds and puts the cartridge together. All of it is made here.
(c) 2027 Pascal Papara. GPL v2 or later."""
import math, re, struct, sys
from pathlib import Path

BAYER = (0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5)
tiles, names = [bytes(128)], {}


def canvas(w, h): return [[0] * w for _ in range(h)]


def shade(v, n, x, y):  # v 0..1 to one of n steps, mixed between two of them
    return max(0, min(n - 1, int(v * (n - 1) + (BAYER[(y & 3) * 4 + (x & 3)] + .5) / 16)))


def ball(c, cx, cy, rx, ry, first, n, light=(-.45, -.75, .5)):
    for y in range(len(c)):
        for x in range(len(c[0])):
            u, v = (x + .5 - cx) / rx, (y + .5 - cy) / ry
            d = u * u + v * v
            if d <= 1:
                z = math.sqrt(1 - d)
                c[y][x] = first + shade(max(0, .22 + .8 * (u * light[0] + v * light[1] + z * light[2])), n, x, y)


def shape(c, points, colour):
    for y in range(len(c)):
        for x in range(len(c[0])):
            px, py, inside = x + .5, y + .5, False
            for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
                if (ay > py) != (by > py) and px < (bx - ax) * (py - ay) / (by - ay) + ax: inside = not inside
            if inside: c[y][x] = colour(x, y) if callable(colour) else colour


def outline(c, colour):
    h, w = len(c), len(c[0])
    edge = [(x, y) for y in range(h) for x in range(w) if not c[y][x] and any(
        0 <= x + i < w and 0 <= y + j < h and c[y + j][x + i] for i, j in ((1, 0), (-1, 0), (0, 1), (0, -1)))]
    for x, y in edge: c[y][x] = colour


def put(name, c):  # column by column, as the sprites want it
    names[name] = len(tiles)
    for tx in range(0, len(c[0]), 16):
        for ty in range(0, len(c), 16):
            t = bytearray(128)
            for y in range(16):
                for x in range(16):
                    v = c[ty + y][tx + x]
                    at = (0 if x & 8 else 64) + y * 4
                    for bit, byte in enumerate((0, 2, 1, 3)): t[at + byte] |= (v >> bit & 1) << (x & 7)
            tiles.append(bytes(t))


def colour(r, g, b):
    def five(v): return max(0, min(31, round(v / 255 * 31)))
    r, g, b = five(r), five(g), five(b)
    return (r & 1) << 14 | (g & 1) << 13 | (b & 1) << 12 | r >> 1 << 8 | g >> 1 << 4 | b >> 1


def ramp(stops, n):
    out = []
    for i in range(n):
        p = i / (n - 1) * (len(stops) - 1)
        k = min(int(p), len(stops) - 2)
        out.append(tuple(a + (b - a) * (p - k) for a, b in zip(stops[k], stops[k + 1])))
    return out


def draw():
    # the boat: 1-7 yellow, 8-11 steel, 12-13 glass, 14 edge, 15 red
    for k in range(2):
        c = canvas(32, 16)
        shape(c, [(13, 6), (14, 1), (19, 1), (21, 6)], lambda x, y: 6 - (x > 17) * 2)
        shape(c, [(16, 0), (17, 0), (17, 2), (16, 2)], 10)
        shape(c, [(3, 3), (7, 7), (7, 11), (3, 15)], lambda x, y: 3 + (y < 9) * 2)
        ball(c, 16.5, 9.5, 11.5, 5, 1, 7)
        ball(c, 22.5, 8.5, 2.6, 2.4, 12, 2); ball(c, 16, 8.5, 1.6, 1.6, 12, 2); ball(c, 11.5, 8.5, 1.6, 1.6, 12, 2)
        shape(c, [(9, 12), (24, 12), (22, 13), (11, 13)], 15)
        for y in range(7, 13): c[y][1 + k] = 8 + ((y + k) & 1) * 3
        c[9][2] = c[9][3] = 9
        outline(c, 14)
        put('BOAT%d' % k, c)
    # a fish that looks to the left: 1-8 body, 9-11 fins, 12 white, 13 black, 14 edge
    for k in range(2):
        c = canvas(16, 16)
        s = 2 if k else 0
        shape(c, [(10, 8), (15, 2 + s), (14, 8), (15, 14 - s)], lambda x, y: 9 + (x + y) % 3)
        shape(c, [(6, 5), (9, 1 + k), (11, 5)], 10)
        ball(c, 7, 8, 5.6, 4.4, 1, 8)
        ball(c, 4.5, 7, 1.6, 1.6, 12, 1); c[7][3] = 13
        shape(c, [(7, 9), (10, 11 + k), (7, 11)], 11)
        outline(c, 14)
        put('FISH%d' % k, c)
    # jellyfish
    for k in range(2):
        c = canvas(16, 16)
        for i in range(4):
            for y in range(8, 16 - (i + k) % 2 * 2):
                x = 3 + i * 3 + round(1.1 * math.sin(y * .9 + i + k * 2.4))
                c[y][x] = 9 + (y & 1)
        ball(c, 8, 7.5, 6.4 + k * .6, 6.3 - k * .8, 1, 8)
        for y in range(10, 16):
            for x in range(16):
                if c[y][x] and c[y][x] < 9: c[y][x] = 0
        c[7][5] = c[7][10] = 13; c[6][5] = c[6][10] = 12
        outline(c, 14)
        put('JELLY%d' % k, c)
    # mine
    for k in range(2):
        c = canvas(16, 16)
        for a in range(8):
            for r in (5, 6, 7):
                c[int(8 + r * math.sin(a * math.pi / 4))][int(8 + r * math.cos(a * math.pi / 4))] = 6
        ball(c, 8, 8, 5.2, 5.2, 1, 8)
        ball(c, 8, 8, 1.8, 1.8, 15 if k else 9, 1)
        outline(c, 14)
        put('MINE%d' % k, c)
    # shots, the bubble that makes the shot stronger, explosions
    c = canvas(16, 16); ball(c, 8, 8, 7, 2, 9, 6, (.6, -.3, .7)); put('SHOT', c)
    c = canvas(16, 16); ball(c, 8, 8, 3.4, 3.4, 1, 8); put('SPIT', c)
    c = canvas(16, 16)
    ball(c, 8, 8, 7.4, 7.4, 9, 6)
    for y in range(16):
        for x in range(16):
            if (x - 7.5) ** 2 + (y - 7.5) ** 2 < 30: c[y][x] = 0
    for y, row in enumerate(('####.', '##.##', '##.##', '####.', '##...', '##...')):
        for x, v in enumerate(row):
            if v == '#': c[5 + y][6 + x] = 7
    put('POWER', c)
    for k in range(5):
        c = canvas(16, 16)
        for y in range(16):
            for x in range(16):
                a, d = math.atan2(y - 7.5, x - 7.5), math.hypot(x - 7.5, y - 7.5)
                out = (3.5, 6, 7.5, 7.8, 7.8)[k] + 1.2 * math.sin(a * 5 + k * 1.7)
                hole = (0, 0, 2.2, 4.6, 6.2)[k] + .9 * math.sin(a * 4 - k)
                if hole <= d < min(out, 8): c[y][x] = 1 + shade(1 - (d - hole) / 8 - k * .14, 15, x, y)
        put('BOOM%d' % k, c)
    # the big one: an angler fish of 64 x 48
    for k in range(2):
        c = canvas(64, 48)
        shape(c, [(48, 24), (63, 8 + 3 * k), (58, 25), (63, 44 - 3 * k)], lambda x, y: 9 + (x + y // 2) % 3)
        shape(c, [(24, 12), (36, 1), (46, 4), (48, 16)], lambda x, y: 9 + (x // 2 + y) % 3)
        ball(c, 31, 26, 23, 17.5, 1, 8)
        for t in range(40):  # the lamp
            a = t / 39 * 2.6
            c[int(14 - 9 * math.sin(a))][int(17 - 6 * (1 - math.cos(a)))] = 11
        ball(c, 5.5, 10.5, 3.6, 3.6, 12, 1)
        shape(c, [(8, 27), (30, 29 - k), (26, 37 + k), (11, 36 + k)], 13)
        for i in range(5):
            x = 11 + i * 3.6
            shape(c, [(x - 1.6, 27.4 + i * .3), (x + 1.6, 27.4 + i * .3), (x, 31.5)], 12)
            shape(c, [(x - .6, 37 + k), (x + 2.6, 37 + k), (x + 1, 33 + k)], 12)
        ball(c, 21, 20, 4.6, 4.6, 12, 1); ball(c, 19.6, 20.5, 2.2, 2.2, 15, 1); c[20][19] = 13
        shape(c, [(34, 27), (45, 24 + 4 * k), (43, 34)], lambda x, y: 9 + (x + y) % 3)
        outline(c, 14)
        put('BOSS%d' % k, c)
    # water, hills far away and the ground. The last two are 512 wide and go round
    c = canvas(16, 224)
    for y in range(224):
        for x in range(16): c[y][x] = 1 + shade(1 - y / 223, 15, x, y)
    put('WATER', c)

    def hills(h, base, waves, x): return base + sum(a * math.sin(2 * math.pi * n * x / 512 + p) for n, a, p in waves)
    far = [hills(80, 34, ((2, 11, 0), (5, 9, 1), (9, 5, 2.2), (23, 2, .5)), x) for x in range(512)]
    c = canvas(512, 80)
    for x in range(512):
        slope = far[(x + 2) % 512] - far[x - 2]
        for y in range(80):
            if y >= far[x]: c[y][x] = 1 + shade(max(0, min(1, .62 - slope * .1 - (y - far[x]) / 90)), 12, x, y)
    put('FAR', c)
    near = [min(14.5, hills(48, 8, ((3, 4, 1), (7, 3, 0), (17, 2, 2), (41, 1, 1)), x)) for x in range(512)]
    c = canvas(512, 48)
    seed = 7
    for x in range(512):
        slope = near[(x + 2) % 512] - near[x - 2]
        for y in range(48):
            seed = seed * 1103515245 + 12345 & 0x7FFFFFFF
            if y >= near[x]: c[y][x] = 1 + shade(max(0, min(1, .8 - slope * .09 - (y - near[x]) / 60 + ((seed >> 16) % 100 - 50) / 420)), 9, x, y)
    for i in range(26):  # weed
        seed = seed * 1103515245 + 12345 & 0x7FFFFFFF
        x0, top = (seed >> 8) % 500 + 5, (seed >> 20) % 9
        for y in range(top, 30):
            x = x0 + round(2 * math.sin(y * .45 + i))
            for d in range(2): c[y][(x + d) % 512] = 10 + (d + (y >> 2)) % 3
    put('NEAR', c)
    # the name
    c = canvas(160, 64)
    for row, (word, x0) in enumerate((('SEA', 44), ('PATROL', 8))):
        for i, ch in enumerate(word):
            dots = {(x, y) for x in range(5) for y in range(7) if font[ord(ch) - 32][x] >> y & 1}
            for y in range(32):
                for x in range(26):
                    px, py = (x - 1) / 4 - .5, (y - 2) / 4 - .5
                    near_dot = any((px - u) ** 2 + (py - v) ** 2 < .52 for u, v in dots)
                    if near_dot or any((u + du, v + dv) in dots and abs((px - u) * dv - (py - v) * du) / math.hypot(du, dv) < .6
                                       and 0 <= (px - u) * du + (py - v) * dv <= du * du + dv * dv
                                       for u, v in dots for du, dv in ((1, 0), (0, 1))):
                        X, Y = x0 + i * 24 + x, row * 32 + y
                        if X < 160: c[Y][X] = 1 + shade(1 - y / 31, 12, x, y)
    outline(c, 14)
    put('LOGO', c)


PALETTES = [
    [(255, 255, 255), (10, 20, 50)] + [(0, 0, 0)] * 13,
    ramp([(96, 52, 0), (220, 140, 0), (255, 244, 130)], 7) + ramp([(60, 70, 84), (220, 230, 240)], 4) + [(40, 130, 200), (190, 250, 255), (16, 12, 30), (226, 40, 30)],
    ramp([(90, 8, 20), (230, 60, 20), (255, 190, 90)], 8) + [(190, 60, 10), (240, 120, 20), (255, 170, 50), (255, 255, 255), (0, 0, 0), (40, 4, 20), (255, 0, 0)],
    ramp([(70, 20, 110), (190, 80, 210), (255, 210, 255)], 8) + [(170, 90, 220), (230, 150, 255), (255, 200, 255), (255, 255, 255), (20, 0, 40), (44, 8, 70), (255, 0, 0)],
    ramp([(24, 28, 36), (90, 100, 116), (220, 228, 236)], 8) + [(90, 20, 20)] * 5 + [(8, 8, 16), (255, 60, 40)],
    ramp([(90, 10, 10), (240, 90, 10), (255, 210, 60), (255, 255, 240)], 15),
    ramp([(150, 0, 60), (255, 80, 120), (255, 240, 240)], 8) + ramp([(20, 110, 200), (120, 230, 255), (255, 255, 255)], 7),
    ramp([(10, 44, 50), (30, 130, 110), (180, 240, 170)], 8) + [(130, 50, 90), (180, 80, 110), (220, 120, 130), (255, 250, 190), (30, 0, 16), (4, 16, 24), (230, 50, 30)],
    ramp([(2, 10, 44), (8, 70, 140), (70, 190, 220)], 15),
    ramp([(6, 30, 76), (24, 92, 140), (70, 160, 180)], 15),
    ramp([(28, 22, 34), (120, 92, 70), (230, 200, 140)], 9) + [(10, 84, 60), (30, 140, 70), (100, 200, 90)] + [(0, 0, 0)] * 3,
    ramp([(210, 50, 20), (255, 180, 30), (255, 255, 210)], 12) + [(255, 255, 255), (20, 10, 50), (0, 0, 0)],
    [(255, 220, 60), (60, 20, 0)] + [(0, 0, 0)] * 13,
    [(255, 255, 255)] * 15,
    ramp([(20, 4, 40), (110, 30, 110), (250, 140, 110)], 15),
    ramp([(40, 10, 60), (110, 40, 110), (190, 90, 120)], 15),
    ramp([(0, 16, 16), (0, 84, 70), (110, 210, 130)], 15),
    ramp([(2, 40, 44), (14, 96, 84), (70, 160, 120)], 15),
]


def text_tiles():
    s = bytearray(0x20000)
    for c in range(96):
        g = [[0] * 8 for _ in range(8)]
        for x in range(5):
            for y in range(8):
                if font[c][x] >> y & 1:
                    g[y][x + 1] = 1
        for y in range(7, 0, -1):
            for x in range(7, 0, -1):
                if not g[y][x] and g[y - 1][x - 1] == 1: g[y][x] = 2
        for y in range(8):
            for x in range(8): s[(c + 32) * 32 + (16, 24, 0, 8)[x >> 1] + y] |= g[y][x] << (x & 1) * 4
    return bytes(s)


def sounds(program):
    m = bytearray(0x20000); m[:len(program)] = program
    assert len(program) <= 0x200
    quiet = [(7, 0x38), (8, 0), (9, 0), (10, 0)]
    lists = {1: quiet, 2: quiet, 3: quiet,
             0x10: [(4, 70), (5, 0), (7, 0x38), (11, 0x90), (12, 1), (10, 16), (13, 0)],             # a shot
             0x11: [(6, 14), (7, 0x1C), (11, 0), (12, 0x0C), (10, 16), (13, 0)],                       # something bursts
             0x12: [(6, 31), (7, 0x1C), (11, 0), (12, 0x30), (10, 16), (13, 0)],                       # something big bursts
             0x13: [(4, 120), (5, 0), (7, 0x38), (11, 0), (12, 0x14), (10, 16), (13, 0)],              # stronger
             0x14: [(4, 0), (5, 3), (7, 0x38), (11, 0), (12, 2), (10, 16), (13, 0)],                   # a hit
             0x20: [(8, 0)], 0x21: [(9, 0)]}
    for n in range(48):
        t = round(125000 / (440 * 2 ** ((n + 36 - 69) / 12)))
        lists[0x40 + n] = [(0, t & 255), (1, t >> 8), (8, 9)]
        lists[0x80 + n] = [(2, t & 255), (3, t >> 8), (9, 10)]
    at = 0x400
    m[at] = 255
    for i in range(256): struct.pack_into('<H', m, 0x200 + 2 * i, at)
    at += 1
    for n, l in lists.items():
        struct.pack_into('<H', m, 0x200 + 2 * n, at)
        for r, v in l: m[at] = r; m[at + 1] = v; at += 2
        m[at] = 255; at += 1
    return bytes(m)


if __name__ == '__main__':
    out = Path(sys.argv[2])
    if sys.argv[1] == 'pictures':
        source = Path(sys.argv[3]).read_text()
        source = source[source.index('letters[96][5]'):]; source = source[:source.index('};')]
        font = [tuple(map(int, g.split(','))) for g in re.findall(r'\{([\d,]+)\}', source)]
        assert len(font) == 96
        draw()
        (out / 'tiles.bin').write_bytes(b''.join(tiles)); (out / 'text.bin').write_bytes(text_tiles())
        h = 'enum { ' + ', '.join('%s = %d' % i for i in names.items()) + ' };\n'
        h += 'static const unsigned short palettes[%d][16] = {\n' % len(PALETTES)
        h += ',\n'.join('{0x8000,' + ','.join('0x%04X' % colour(*c) for c in p) + '}' for p in PALETTES) + ' };\n'
        h += 'static const signed char wave[64] = {' + ','.join(str(round(100 * math.sin(i * math.pi / 32))) for i in range(64)) + '};\n'
        (out / 'gfx.h').write_text(h)
    else:
        p = bytearray((out / 'game.bin').read_bytes().ljust(0x80000, b'\0'))
        p[0::2], p[1::2] = p[1::2], p[0::2]
        c = (out / 'tiles.bin').read_bytes(); c = c.ljust(0x80000, b'\0')
        parts = (bytes(p), (out / 'text.bin').read_bytes(), sounds((out / 'sound.bin').read_bytes()), bytes(0x10000), b'', c)
        head = b'NEO\1' + struct.pack('<6I', *map(len, parts)) + struct.pack('<4I', 2027, 2, 0, 0x193)
        head += b'Sea Patrol'.ljust(33, b'\0') + b'Pascal Papara'.ljust(17, b'\0')
        (out / 'SeaPatrol.neo').write_bytes(head.ljust(4096, b'\0') + b''.join(parts))
