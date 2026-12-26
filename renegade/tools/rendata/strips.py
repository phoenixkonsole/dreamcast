"""Triangles to strips. A strip is a list of corners; the direction of the triangles alternates."""


def strips(triangles):
    triangles = [tuple(map(int, t)) for t in triangles if len(set(map(int, t))) == 3]
    edges = {}
    for i, (a, b, c) in enumerate(triangles):
        for e in ((a, b), (b, c), (c, a)):
            edges.setdefault(e, []).append(i)
    used = bytearray(len(triangles))

    def follow(start, turn, mark):
        t = triangles[start]
        out = [t[turn], t[(turn + 1) % 3], t[(turn + 2) % 3]]
        seen = {start}
        odd = 1
        while True:
            # the next triangle has the last edge; its direction in space alternates
            edge = (out[-2], out[-1]) if not odd else (out[-1], out[-2])
            n = next((i for i in edges.get(edge, ()) if not used[i] and i not in seen), None)
            if n is None:
                break
            seen.add(n)
            out.append(next(v for v in triangles[n] if v != edge[0] and v != edge[1]))
            odd ^= 1
        if mark:
            for i in seen:
                used[i] = 1
        return out

    out = []

    def free(i):
        a, b, c = triangles[i]
        return sum(any(not used[j] for j in edges.get(e, ())) for e in ((b, a), (c, b), (a, c)))
    order = sorted(range(len(triangles)), key=free)
    for i in order:
        if used[i]:
            continue
        best = max(range(3), key=lambda turn: len(follow(i, turn, False)))
        out.append(follow(i, best, True))
    return out


def back(strip):
    """the triangles of a strip, for tests"""
    return [(strip[i], strip[i + 1], strip[i + 2]) if i % 2 == 0 else (strip[i + 1], strip[i], strip[i + 2]) for i in range(len(strip) - 2)]
