"""The order of triangles: neighbours one after the other, so that the engine can join them to strips. A strip
of n triangles has n + 2 corners instead of 3 n. The triangles themselves stay as they are."""
import numpy as np

LONGEST = 24


def in_strips(tris):
    """tris: (n, 3) corners -> the same triangles in another order"""
    rows = np.asarray(tris).reshape(-1, 3).tolist()
    if len(rows) < 3:
        return np.asarray(tris).reshape(-1, 3)
    at = {}                     # side -> triangles
    for n, t in enumerate(rows):
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            at.setdefault((a, b) if a < b else (b, a), []).append(n)
    free = [True] * len(rows)

    def neighbours(n):
        t = rows[n]
        return sum(free[m] and m != n for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])) for m in at[(a, b) if a < b else (b, a)])

    def strip(n, b, c):
        """From triangle n over its side b c."""
        found = [n]
        while len(found) < LONGEST:
            m = next((m for m in at[(b, c) if b < c else (c, b)] if free[m] and m not in found), None)
            if m is None:
                break
            new = [x for x in rows[m] if x != b and x != c]
            if len(new) != 1:
                break
            found.append(m)
            b, c = c, new[0]
        return found
    out, few = [], [[], [], [], []]
    for n in range(len(rows) - 1, -1, -1):
        few[min(3, neighbours(n))].append(n)
    while True:
        # start where the fewest neighbours are left
        n = None
        for k in range(4):
            while few[k] and n is None:
                m = few[k].pop()
                if free[m]:
                    now = min(3, neighbours(m))
                    if now < k:
                        few[now].append(m)
                    else:
                        n = m
            if n is not None:
                break
        if n is None:
            if any(free):
                few[0] = [m for m in range(len(rows)) if free[m]]
                continue
            break
        t = rows[n]
        best = max((strip(n, b, c) for a in range(3) for b, c in ((t[a], t[a - 1]), (t[a - 1], t[a]))), key=len)
        for m in best:
            free[m] = False
        out += best
        for m in best:
            for a, b in ((rows[m][0], rows[m][1]), (rows[m][1], rows[m][2]), (rows[m][2], rows[m][0])):
                for o in at[(a, b) if a < b else (b, a)]:
                    if free[o]:
                        few[min(3, neighbours(o))].append(o)
    return np.asarray(tris).reshape(-1, 3)[out]
