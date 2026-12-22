"""Conservative visibility for portal rectangles on parallel X planes."""
import struct


def visibility_masks(links):
    # A line y=m*x+b can pass through all intervals only if a common
    # slope exists for every pair. Z is independent. Expand edges slightly
    # to retain grazing rays in the single-precision renderer.
    rows = [1 << i for i in range(16)]
    outgoing = [[] for _ in rows]
    for a, b, x, y0, y1, z0, z1, _ in links:
        outgoing[a].append((b, (x, y0, y1, z0, z1)))

    def visit(source, room, path, slopes):
        for dest, door in outgoing[room]:
            limits = list(slopes)
            for prev in path:
                dx = door[0] - prev[0]
                if dx <= 0:
                    raise ValueError("Non-increasing portal planes")
                for axis in (1, 3):
                    low = (door[axis] - prev[axis+1] - 0.125) / dx
                    high = (door[axis+1] - prev[axis] + 0.125) / dx
                    limits[axis-1] = max(limits[axis-1], low)
                    limits[axis] = min(limits[axis], high)
            if limits[0] > limits[1] or limits[2] > limits[3]:
                continue
            rows[source] |= 1 << dest
            rows[dest] |= 1 << source
            visit(source, dest, path + [door], limits)

    for source in range(16):
        visit(source, source, [], [-float("inf"), float("inf")] * 2)
    return rows


def add_pvs(doors):
    tag, count = struct.unpack_from("<4sI", doors)
    if tag == b"DCP1":
        links = [(i, i+1, *record) for i, record in
                 enumerate(struct.iter_unpack("<5fI", doors[8:]))]
    else:
        links = list(struct.iter_unpack("<II5fI", doors[8:]))
    return (struct.pack("<4sI", b"DCP3", count)
            + b"".join(struct.pack("<II5fI", *link) for link in links)
            + struct.pack("<16H", *visibility_masks(links)))
