"""The values of the game for the viewer: points, times, how hard something hits, how much a boss takes. (c) 2026 Pascal Papara, GPL v3.

RULES.TXT, a line for each value that was found: name, value. They are read from the program of the player's own game, never kept here.
ROWS has for each value its name, a value of our own, which holds where none can be read (viewer/values.h has the same), and how the place is found where
the program uses it: a few bytes in hexadecimal before and after it. All that may differ or is a value itself is a star there, *4 for four bytes; what is read is
  <b <h <i  a whole number of one, two or four bytes     <f  a fraction     <a  the address of a fraction     <s  the same, its root     <r  a fraction, 1 through it
A place counts only if there is exactly one of its kind, and a value only if it is not ten times as large or as small as ours.
What has to fit together (GROUPS) is taken as a whole or not at all."""
import math
import re
import struct

ROWS = """
rings_a               4  8b 07 8b 48 0c 6a <b 52 03 cf 51 e8 *4
rings_b               8  8b 0f 8b 51 0c 6a <b 50 03 d7 52 e8 *4
rings_c              16  8b 17 8b 42 0c 6a <b 51 03 c7 50 e8 *4
worth_a              20  e8 *4 bd <i e9 *4 8b 4f 14 8b 51 30 8b 07
worth_b              40  e8 *4 bd <i e9 *4 8b 57 14 8b 42 30 8b 0f
worth_c              80  80 88 06 02 00 00 * bd <i be *4 8b 5c 24 10
worth_item          150  e8 *4 bd <i e9 *4 8b 17 8b 42 08 8b 4f 14
worth_full          400  25 *4 05 <i 8b d0 8b 46 30 33 c9 e8 *4
worth_less         -320  25 <i 05 *4 8b d0 8b 46 30 33 c9 e8 *4
fast_time           800  68 *4 66 c7 80 00 02 00 00 <h e8 *4 59
sure_time          1200  0f be 78 38 66 c7 80 02 02 00 00 <h e8 *4 68 *4
still_time          540  66 c7 87 04 02 00 00 <h 8b 44 24 10
loose_time          200  8b 4c 24 04 c7 05 *4 <f c7 05 *4 *4 c7 05 *4 *4 64 89 0d 00 00 00 00
loose_up             .8  c7 05 *4 <f c7 05 *4 *4 64 89 0d 00 00 00 00
loose_slide          .5  c7 05 *4 <f 64 89 0d 00 00 00 00 83 c4 *
loose_fall         .045  d8 25 <a d9 9e b0 00 00 00 81 c6 *4
bonus_quick         100  03 c1 83 f8 <b c7 85 e0 00 00 00 *4 7e *
bonus_most        40000  83 f8 * c7 85 e0 00 00 00 <i 7e * b9 *4
bonus_end           600  7e * b9 <i 2b c8 8d 14 89 c1 e2 * 89 95 e0 00 00 00
bonus_each            4  7e * b9 *4 2b c8 8d 14 89 c1 e2 <b 89 95 e0 00 00 00
bonus_level         400  0f be 45 28 ba <i 8b ce e8 *4 fe 84 2e d0 00 00 00
blast_off           200  e8 *4 66 81 bd 4e 01 00 00 <h 7d * e8 *4
blast_flash         230  66 89 85 4e 01 00 00 eb * 66 3d <h 7e * 66 3d *2 7d * a8 *
blast_flash2        300  a8 * 74 * 66 3d <h 7e * 66 3d *2 7d * a8 * 75 *
blast_calm          360  7e * 66 3d <h 7d * a8 * 75 * 80 8d 1e 02 00 00 *
blast_end           450  66 81 bd 4e 01 00 00 <h 7e * 0f be 4d 38
blast_drain         640  66 c7 85 fe 01 00 00 <h e8 *4 85 c0
dark_call            15  66 3d <h 0f 85 *4 0f be 8d 10 01 00 00
dark_dim             60  89 85 30 02 00 00 e9 *4 66 3d <h 7e * 66 3d *2 7d * a8 *
dark_dim2            90  7e * 66 3d <h 7d * a8 * 74 * 80 8d 1d 02 00 00 *
dark_globes          75  66 3d <h 0f 85 *4 8b bd 2c 02 00 00
dark_hit            170  e9 *4 66 3d <h 7e * 66 3d *2 0f 85 *4 8b 15 *4
dark_end            300  e9 *4 33 c0 66 8b 85 4e 01 00 00 66 3d <h 8d 48 01 66 89 8d 4e 01 00 00 7e * e8 *4 0f be 4d 38 66 c7 85 4e 01 00 00 *2
rose_call            40  66 3d <h 75 * 0f be 85 10 01 00 00
rose_call2          100  66 3d <h 0f 85 *4 0f be 8d 11 01 00 00
rose_hit            170  66 81 f9 <h 0f 85 *4 8b b5 2c 02 00 00
rose_out             20  05 *4 d8 0d <a 25 *4 d9 04 85 *4 89 54 24 28
rose_up              35  d8 c2 6a * d9 5c 24 2c d9 44 24 30 d8 05 <a d9 5c 24 30 d9 44 24 34 d8 c1 d9 5c 24 34 dd d8 dd d8 e8 *4 83 c4 * 85 c0 74 *
band_a               30  66 8b 85 4e 01 00 00 66 3d <h 75 * 8b 85 14 01 00 00
band_b               70  e9 *4 66 3d <h 75 * 8b 85 18 01 00 00
band_c              220  74 * 66 3d <h 75 * 8b 85 1c 01 00 00
band_end            700  66 3d <h 8d 50 01 66 89 95 4e 01 00 00
drain_rose          900  eb * c7 44 24 10 <r eb * c7 44 24 10 *4 eb * 0f be 55 3a
blast_far           280  ff 24 85 *4 d8 1d <s df e0 f6 c4 * 7a *
lost_safe           130  66 c7 87 e0 02 00 00 <h d9 87 08 01 00 00
pawn_hard             2  3c * b9 <f 7c * 3c * 7f * c7 85 a4 01 00 00 *4
pawn_gold_hard        8  c7 85 a4 01 00 00 <f 66 c7 45 36 *2 eb *
pawn_light_hard       1  c7 85 a4 01 00 00 <f 66 c7 45 36 *2 8b c5
worth_pawn          150  0f be 88 c2 00 00 00 0f be 42 38 ba <i 5e e9 *4 3c * 7c *
worth_gold          450  8b 86 30 02 00 00 68 <i 52 e8 *4 5e
worth_king          250  0f be 88 c2 00 00 00 0f be 42 38 ba <i 5e e9 *4 cc cc
worth_flyer          80  50 bf <i e8 *4 eb * 8b 8b f8 02 00 00
pawn_run           1.25  c7 86 b8 01 00 00 <f d9 47 10 e8 *4
pawn_stroll          .6  0f 85 *4 d8 15 <a 56 8b 35 *4 df e0 f6 c4 *
pawn_faster         .25  c7 86 a8 01 00 00 *4 c7 86 ac 01 00 00 <f
pawn_turn           400  c7 86 80 01 00 00 <i 81 8e 88 01 00 00 *4
pawn_look           150  e8 *4 3d <i 7d * 8a 87 4e 02 00 00 3c *
shot_gathers        .93  8d 86 fc 00 00 00 d8 0d <a 50 8d 4c 24 1c
shot_far            900  8d 49 00 81 3a <i 75 * 8b f8 40 83 c2 *
swirl_grow         .025  8b 87 d8 00 00 00 68 <f 6a * 50 e8 *4 d9 97 d8 00 00 00
swirl_time          100  d8 1d <a 66 89 8f b6 00 00 00 df e0
bomb_grow           .03  8b 8d 28 01 00 00 68 <f 68 *4 51 89 85 1c 01 00 00
bomb_fall           .05  d8 25 <a d9 9e 04 01 00 00 8d ae f4 00 00 00
bomb_slide           .5  8d bd 00 01 00 00 d8 0d <a 57 d9 1f
bomb_rest           .15  d9 9d 08 01 00 00 e8 *4 d8 1d <a 83 c4 * df e0 f6 c4 * 7a *
missile_far         140  e8 *4 d8 1d <a df e0 f6 c4 * 75 * c6 86 e9 00 00 00 *
gum_grow            .04  8b 87 1c 01 00 00 68 <f 68 *4 50 e8 *4
gum_slow            .97  d8 0d <a d9 9f 10 01 00 00 d9 87 14 01 00 00
gum_far             140  e8 *4 d8 1d <a df e0 f6 c4 * 75 * c6 87 e9 00 00 00 *
gum_time            200  db 44 24 10 d8 1d <a df e0 f6 c4 * 75 * c6 87 e9 00 00 00 *
breath_time          80  0f 85 *4 8a 8d bb 00 00 00 80 f9 * 75 * d9 85 ac 03 00 00 d8 1d <a df e0 f6 c4 * 74 * 80 f9 * 75 * d9 85 ac 03 00 00 d8 1d *4 df e0 f6 c4 * 74 *
fist_hard             2  c7 44 24 14 <i 8a 9f bb 00 00 00
fist_harder           5  7f * c7 44 24 14 <i eb * c7 44 24 14 *4
sure_hard            12  e9 *4 bb *4 bf <i b8 *4 e9 *4 b9 *4 b8 *4 e9 *4 8a 82 09 02 00 00
dash_b                2  bf *4 eb * bf <i eb * bb *4 eb * 8b 6c 24 1c
dash_c                4  eb * bb *4 bf <i eb * bf *4 eb * bb *4 eb * 8b 6c 24 1c
rail_fast            18  85 c0 c7 44 24 2c <f 74 * c7 44 24 2c *4
rail_slow            14  c7 44 24 2c <f 83 ff * d9 85 3c 02 00 00
rail_stand            7  c7 44 24 2c <f 75 * d9 85 3c 02 00 00
rail_down           1.5  75 * d8 0d <a d9 5c 24 10 eb * d8 0d *4
rail_up             .75  eb * d8 0d <a d9 5c 24 10 eb * 83 f8 *
rail_down_stand     .65  d9 85 3c 02 00 00 d8 0d <a d9 5c 24 10 eb *
hawk_hp              80  c7 86 f4 00 00 00 <f 66 c7 46 2e *2 c6 86 f9 00 00 00 *
alba_hp              80  c7 86 f4 00 00 00 <f 66 c7 46 2e *2 8b 9e b0 00 00 00
alba_a_hp            12  c7 85 f4 00 00 00 <f 66 c7 45 2e *2 8b 95 b0 00 00 00
alba_b_hp             8  33 db c7 85 f4 00 00 00 <f 66 c7 45 2e *2 8b b5 b0 00 00 00 81 e6 *4 8b d6
alba_c_hp             4  c7 85 f4 00 00 00 <f 66 c7 45 2e *2 8b bd b0 00 00 00
"""
ROWS = [(n, float(own), how) for n, own, how in (row.split(None, 2) for row in ROWS.strip().split("\n"))]
CAMERA = [("cam_" + c, v) for c, v in zip("abcdef", (45.0, 150.0, 500.0, 1500.0, 3000.0, 20000.0))]     # how long a camera takes, in ticks
GROUPS = "blast_ dark_ rose_ band_ bonus_ bomb_ gum_ rail_ fist_ dash_ cam_".split()
OWN = {**{n: v for n, v, _ in ROWS}, **dict(CAMERA)}
SIZE = {"b": 1, "h": 2}


def sections(program):
    """[(address, size, place in the file, size there, can it be run), ...] and the address of the whole, or None"""
    try:
        at = struct.unpack_from("<I", program, 60)[0]
        if program[:2] != b"MZ" or program[at:at + 4] != b"PE\0\0":
            return None
        count, more, base = struct.unpack_from("<H", program, at + 6)[0], struct.unpack_from("<H", program, at + 20)[0], struct.unpack_from("<I", program, at + 52)[0]
        rows = [struct.unpack_from("<4I", program, at + 24 + more + 40 * i + 8) + struct.unpack_from("<I", program, at + 24 + more + 40 * i + 36) for i in range(min(count, 96))]
        return base, [(a, size, there, long, bool(flags & 0x20000000)) for size, a, long, there, flags in rows]
    except struct.error:
        return None


def pattern(how):
    """-> what to look for, and the kind of the value, which is its only group"""
    out, kind = b"", ""
    for word in how.split():
        if word[0] == "*":
            out += b"[\\s\\S]{%d}" % int(word[1:] or 1)
        elif word[0] == "<":
            kind = word[1]
            out += b"([\\s\\S]{%d})" % SIZE.get(kind, 4)
        else:
            out += re.escape(bytes.fromhex(word))
    return re.compile(out), kind


def cameras(program):
    """six lengths, each longer than the one before, each with a number behind it; the first five stand in another table as well, right before them"""
    for m in re.finditer(rb"(?=([\s\S]{40})\1)", program):
        if m.start() % 4 == 0 and m.start() + 88 <= len(program):
            v = struct.unpack_from("<12f", program, m.start() + 40)[::2]
            if all(a < b for a, b in zip(v, v[1:])) and all(1 <= x < 1e6 and x == int(x) for x in v):
                return v
    return None


def found(program):
    """{name: value} of a program, only what fits together; empty if it is none, or if it is locked"""
    out = single(program)
    for g in GROUPS:
        all_ = [n for n in OWN if n.startswith(g)]
        if not all(n in out for n in all_):
            for n in all_:
                out.pop(n, None)
    return out


def single(program):
    """{name: value}, each for itself"""
    head = sections(program)
    if not head:
        return {}
    base, parts = head
    codes = [program[there:there + (min(long, size) if size else long)] for _, size, there, long, runs in parts if runs]

    def at(address):
        for a, _, there, long, _ in parts:
            if 0 <= address - base - a <= long - 4:
                return struct.unpack_from("<f", program, there + address - base - a)[0]
        return math.nan
    out = {}
    for name, own, how in ROWS:
        rule, kind = pattern(how)
        hits = [m for code in codes for m in _two(rule, code)]
        if len(hits) != 1:
            continue
        raw = hits[0]
        if kind in "bhi":
            v = float(int.from_bytes(raw, "little", signed=True))
        elif kind in "fr":
            v = struct.unpack("<f", raw)[0]
        else:
            v = at(struct.unpack("<I", raw)[0])
        if kind == "s":
            v = math.sqrt(v) if v > 0 else math.nan
        elif kind == "r":
            v = 1 / v if v else math.nan
        if .1 <= v / own <= 10:                         # not for what is no number either
            out[name] = v
    for (name, own), v in zip(CAMERA, cameras(program) or ()):
        if .1 <= v / own <= 10:
            out[name] = v
    return out


def _two(rule, code):
    """what the first two places hold, if they are there"""
    out = []
    m = rule.search(code)
    while m and len(out) < 2:
        out.append(m[1])
        m = rule.search(code, m.start() + 1)
    return out


def write(programs):
    """-> RULES.TXT, and the names of what was not found"""
    best = max((found(p) for p in programs), key=len, default={})
    return "".join(f"{n} {v:.6g}\n" for n, v in best.items()).encode(), [n for n in OWN if n not in best]
