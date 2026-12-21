"""Build a DCP1 corridor from id Tech 4 portal areas in shared coordinates."""
import argparse
from pathlib import Path
import struct
import numpy as np
from area import encode_model
from d3dc.proc import parse_proc


def export(data, directory, origin=(0, 0, 0), closed=()):
    world = parse_proc(data)
    models = world.areas()
    n = len(models)
    if not 2 <= n <= 16 or len(world.portals) != n-1:
        raise ValueError("Expected 2..16 rooms in one chain")
    if any(i < 0 or i >= n-1 for i in closed):
        raise ValueError("Unknown door number")
    rooms = {m.name: m for m in models}
    if set(rooms) != {f"_area{i}" for i in range(n)}:
        raise ValueError("Areas must be numbered consecutively from zero")
    doors = bytearray(struct.pack("<4sI", b"DCP1", n-1))
    last = 2
    for i, portal in enumerate(sorted(world.portals, key=lambda p: min(p.areas))):
        points = np.asarray(portal.points-origin, dtype=np.float32)
        if sorted(portal.areas) != [i, i+1] or points.shape != (4, 3):
            raise ValueError("Expected one rectangular portal per adjacent pair")
        if not np.all(np.abs(points) <= 65536):
            raise ValueError("Invalid portal coordinates")
        x, y0, z0 = points.min(axis=0)
        _, y1, z1 = points.max(axis=0)
        corners = {(x, y, z) for y in (y0, y1) for z in (z0, z1)}
        if x <= last or len(corners) != 4 or set(map(tuple, points)) != corners:
            raise ValueError("Doors must be rectangular, perpendicular to +X and spaced over 16 units")
        doors.extend(struct.pack("<5fI", x, y0, y1, z0, z1, int(i in closed)))
        last = float(x)+16
    blobs = [encode_model(rooms[f"_area{i}"], origin) for i in range(n)]
    directory.mkdir(parents=True, exist_ok=False)
    for i, blob in enumerate(blobs):
        (directory / f"r{i:02}.bin").write_bytes(blob)
    (directory / "portals.bin").write_bytes(doors)


def corridor():
    """Four original calibration chambers, each larger than one streaming chunk."""
    models = []
    edges = [-64, 48, 160, 272, 384]
    for i, (start, end) in enumerate(zip(edges, edges[1:])):
        faces = []

        def quad(a, b, d, color):
            c = tuple(x+y-z for x, y, z in zip(b, d, a))
            vs = " ".join(f"({x} {y} {z} 0 0 0 0 1)" for x, y, z in (a, b, c, d))
            faces.append(f'{{ "rgb/{color}" 4 6 {vs} 0 1 2 0 2 3 }}')

        color = ["377791", "925437", "457357", "6a4282"][i]
        for x in range(start, end, 16):
            for y in range(-96, 96, 24):
                quad((x,y,-48), (x+16,y,-48), (x,y+24,-48), "434b55")
            for y in (-96, 96):
                quad((x,y,-48), (x+16,y,-48), (x,y,80), color)
            quad((x,-96,80), (x+16,-96,80), (x,96,80), "293544")
        for x in (start, end):
            strips = [(-96,96,-48)] if x in (edges[0], edges[-1]) else [
                (-96,-32,-48), (32,96,-48), (-32,32,48)]
            for a, b, z in strips:
                quad((x,a,z), (x,b,z), (x,a,80), color)
        models.append(f'model {{ "_area{i}" {len(faces)} ' + " ".join(faces) + " }")
    links = [f"4 {i} {i+1} ({x} -32 -48) ({x} 32 -48) ({x} 32 48) ({x} -32 48)"
             for i, x in enumerate(edges[1:-1])]
    return ("mapProcFile003 " + " ".join(models) + " interAreaPortals { 4 3 "
            + " ".join(links) + " }").encode()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--proc", type=Path)
    source.add_argument("--test-corridor", action="store_true")
    parser.add_argument("--origin", nargs=3, type=float, default=(0,0,0))
    parser.add_argument("--closed", type=int, action="append", default=[])
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    export(args.proc.read_bytes() if args.proc else corridor(), args.directory,
           args.origin, args.closed)
