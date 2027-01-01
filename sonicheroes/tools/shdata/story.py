"""The order of films and levels of each team, and what it takes for a mark. (c) 2026 Pascal Papara, GPL v3.

GAME.TXT, a line for each thing:
  team 0 E0000 S01 S02 S20 ...        what comes one after the other: films (Exxxx.SHF) and levels (Sxx.SHM), as far as they are there; team 4: the last story
  rank S01 450 500 550 600 ...        points / 100 for the marks D, C, B, A, for each of the four teams
  from S01 0 20 2960 32768 1 370 ...  where each of five teams begins: place, turn (65536: once around), 1: it runs on by itself, 2: it comes flying, and for how many ticks; the fifth: the last story
  boss S20 BS_EGGHA                   the file with the models of a boss
  scene 0 S04 E0003 1                 a scene in a level (Exxxx.SHE): team, level, which one; 1: at the beginning of a level, 0: before a boss
  time S20 240 180 120 60 ...         the same for a boss: seconds, as short as that or shorter
Both are read from the program of the player's own game, never kept here. Where it cannot be read the levels come in the order of their numbers, and the viewer has marks of its own."""
import struct


def level(number):
    """the numbers in the program -> those of the files: bosses come after the levels there"""
    for first, last, to in (2, 15, 1), (16, 24, 20), (25, 25, 29), (36, 36, 31):
        if first <= number <= last:
            return f"S{number - first + to:02d}"
    return None


def order(program):
    """[[film as a number, or name of a level], ...] for five teams, or None. A table of rows: running number, kind (0 level, 1 film, 2 the end), which one"""
    at = program.find(struct.pack("<9I", 0, 1, 0, 1, 0, 2, 2, 0, 3))
    if at < 0:
        return None
    teams, row, n = [], [], 0
    while len(teams) < 5:
        for gap in (0, 4, 8, 12) if not row else (0,):
            if at + gap + 12 <= len(program) and struct.unpack_from("<I", program, at + gap)[0] == n:
                break
        else:
            return None
        _, kind, which = struct.unpack_from("<3I", program, at + gap)
        at, n = at + gap + 12, n + 1
        if kind == 2:
            teams.append(row)
            row = []
        elif kind == 1 and which < 1000:
            row.append(which)
        elif kind == 0 and level(which):
            row.append(level(which))
        else:
            return None
    return teams


def marks(program):
    """({level: 16 x points / 100}, {boss: 16 x seconds})"""
    def rows(first, good, read):
        at = program.find(struct.pack("<I", first))
        while at >= 0:
            out, k = {}, at
            while k + 36 <= len(program) and level(struct.unpack_from("<I", program, k)[0]):
                v = read(program, k + 4)
                if not all(good(v[i:i + 4]) for i in range(0, 16, 4)):
                    break
                out.setdefault(level(struct.unpack_from("<I", program, k)[0]), v)
                k += 36
            if len(out) >= 8:
                return out
            at = program.find(struct.pack("<I", first), at + 1)
        return {}

    def points(p, k):
        return struct.unpack_from("<16h", p, k)

    def seconds(p, k):
        b = p[k:k + 32]
        return tuple(b[i] * 60 + b[i + 1] if b[i + 1] < 60 else -1 for i in range(0, 32, 2))
    return rows(2, lambda v: 20 <= v[0] < v[1] < v[2] < v[3] < 5000, points), rows(16, lambda v: 0 < v[3] < v[2] < v[1] < v[0] < 3600, seconds)


def starts(program):
    """{level: five rows of x, y, z, turn, how, ticks}: a table of rows of 36 numbers, the first one is the level, those of the levels one after the other"""
    def row(at):
        out = []
        for k in range(5):
            x, y, z, turn, zero, how, ticks = struct.unpack_from("<3f4i", program, at + 4 + 28 * k)
            if not all(v == v and abs(v) < 1e6 for v in (x, y, z)) or abs(turn) > 65536 or zero or not 0 <= how <= 2 or not 0 <= ticks < 2000:
                return None
            out.append((round(x), round(y), round(z), turn & 0xffff, how, ticks))
        return out
    at = program.find(struct.pack("<I", 2))
    while at >= 0:
        k, out = at, {}
        while k + 144 <= len(program):
            number, = struct.unpack_from("<I", program, k)
            r = level(number) and number == 2 + len(out) and row(k)
            if not r:
                break
            out[level(number)] = r
            k += 144
        if len(out) >= 14:
            return out
        at = program.find(struct.pack("<I", 2), at + 1)
    return {}


# which archive has the boss of a level
BOSSES = {"bs_egghawk.one": ("S20",), "bs_albatross.one": ("S23",), "bs_kingpawn.one": ("S26",), "en_metalsonic1st.one": ("S27",), "en_metalsonic2nd.one": ("S28",)}


def write(programs, levels, films, teams, scenes={}, bosses={}):
    """GAME.TXT; None of the programs can be read: in the order of the numbers"""
    told, points, times, places = None, {}, {}, {}
    for p in programs:
        told = told or order(p)
        if not points:
            points, times = marks(p)
        places = places or starts(p)
    levels, out = [n.upper() for n in levels], []
    for t in range(5):
        if (t if t < 4 else 0) not in teams:            # the last story is for more than one team; here the first one runs it
            continue
        row = told[t] if told else levels if t < 4 else []
        row = [f"E{n:04d}" if isinstance(n, int) else n for n in row]
        row = [n for n in row if n in levels or n in films]
        if any(n in levels for n in row):
            out.append(f"team {t} " + " ".join(row))
    for what, table in ("rank", points), ("time", times):
        out += [f"{what} {n} " + " ".join(map(str, v)) for n, v in sorted(table.items()) if n in levels]
    out += [f"from {n} " + " ".join(str(x) for r in v for x in r) for n, v in sorted(places.items()) if n in levels]
    out += [f"scene {t} {n} E{e:04d} {f}" for (t, e, n), f in sorted(scenes.items()) if n and n in levels]
    out += [f"boss {n} {name}" for n, name in sorted(bosses.items()) if n in levels]
    return ("\n".join(out) + "\n").encode(), told is not None and bool(points)
