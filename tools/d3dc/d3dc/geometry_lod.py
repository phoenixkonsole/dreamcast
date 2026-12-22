"""Coalesce runs of matching rectangular tiles on the quantized grid."""


def rectangle(first, second):
    (a, b, c), color = first
    (p, q, d), other = second
    if color != other or (a, c) != (p, q):
        return None
    # Require two nonzero perpendicular grid edges and an exact fourth corner.
    u = [i for i in range(3) if a[i] != b[i]]
    v = [i for i in range(3) if a[i] != d[i]]
    if len(u) != 1 or len(v) != 1 or u == v:
        return None
    if any(a[i]+c[i] != b[i]+d[i] for i in range(3)):
        return None
    return a, b, c, d


def simplify(faces):
    """Only remove internal edges. Keep winding, holes and colour boundaries."""
    i = 0
    while i < len(faces):
        tile = i+1 < len(faces) and rectangle(faces[i], faces[i+1])
        if not tile:
            yield faces[i]
            i += 1
            continue
        a, b, c, d = tile
        color = faces[i][1]
        i += 2
        while i+1 < len(faces) and faces[i][1] == color:
            nxt = rectangle(faces[i], faces[i+1])
            if not nxt:
                break
            p, q, r, s = nxt
            if (p, q) == (d, c):
                end = s
                replace_v = True
            elif (p, s) == (b, c):
                end = q
                replace_v = False
            else:
                break
            # Cap the merged span at 64 units to limit lighting interpolation.
            prev = d if replace_v else b
            if any((e-t)*(t-x) < 0 or abs(e-x) > 64*16
                   for x, t, e in zip(a, prev, end)):
                break
            if replace_v:
                d = s
            else:
                b = q
            c = r
            i += 2
        yield [a, b, c], color
        yield [a, c, d], color
