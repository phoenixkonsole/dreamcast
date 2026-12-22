"""Build a DCP1 corridor from id Tech 4 portal areas in shared coordinates."""
import argparse
from pathlib import Path
import struct
import numpy as np
from area import encode_model
from d3dc.proc import parse_proc
from d3dc.geometry_lod import simplify
from d3dc.visibility import add_pvs
from d3dc.stripify import order_faces, cache_order


def bake_light(point, lights):
    """Static diffuse intensity in unsigned Q1.15, in viewer coordinates."""
    x, y, z = (v / 16 for v in point)
    intensity = 0.46
    for px, py, pz, power, falloff in lights:
        distance2 = (x-px)**2 + (y-py)**2 + (z-pz)**2
        intensity += power / (1 + distance2 / falloff)
    return round(min(65535 / 32768, intensity) * 32768)


def pack_indexed(blob, strips=False, lights=None, lod=False):
    """Quantize on the world grid before choosing each room's local base."""
    vertices = {}
    faces = bytearray()
    quantized = []
    for face in struct.iter_unpack("<9fI", blob[8:]):
        points = [tuple(round(x * 16) for x in face[j:j+3]) for j in (0, 3, 6)]
        a, b, c = np.asarray(points, dtype=np.int64)
        if not np.any(np.cross(b - a, c - a)):
            raise ValueError("Degenerate triangle on 1/16-unit grid")
        quantized.append((points, face[-1]))
    distant = list(simplify(quantized)) if lod else []
    if len(distant)*4 > len(quantized)*3:
        distant = []
    if strips:
        distant = list(order_faces(distant))
        quantized = list(order_faces(quantized))
        vertices = {p: i for i, p in enumerate(cache_order(quantized))}
    for points, color in quantized:
        ids = [vertices.setdefault(p, len(vertices)) for p in points]
        faces.extend(struct.pack("<3HI", *ids, color))
    base = tuple(map(min, zip(*vertices)))
    tag = b"DCA2" if lights is None else b"DCA3"
    if distant:
        tag = b"DCA4"
    result = bytearray(struct.pack("<4sII3i", tag, len(faces)//10, len(vertices), *base))
    for point in vertices:
        delta = tuple(v - lo for v, lo in zip(point, base))
        if max(delta) > 65535:
            raise ValueError("Room spans more than 65535 grid steps, use DCA1")
        result.extend(struct.pack("<3H", *delta))
    if distant:
        result.extend(struct.pack("<II", len(distant), int(lights is not None)))
    if lights is not None:
        for point in vertices:
            result.extend(struct.pack("<H", bake_light(point, lights)))
    result.extend(faces)
    for points, color in distant:
        result.extend(struct.pack("<3HI", *(vertices[p] for p in points), color))
    return result


def export(data, directory, origin=(0, 0, 0), closed=(), indexed=False, strips=False, lights=None, pvs=False, lod=False):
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
    if indexed or strips or lod or lights is not None:
        blobs = [pack_indexed(blob, strips, lights, lod) for blob in blobs]
    if pvs:
        doors = add_pvs(doors)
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


def export_graph(data, directory, origin=(0, 0, 0), closed=(), indexed=False, strips=False, lights=None, pvs=False, lod=False):
    """DCP2 uses the portal's first area on the lower-X side."""
    world = parse_proc(data)
    rooms = {m.name: m for m in world.areas()}
    n = len(rooms)
    links = world.portals
    if not 2 <= n <= 16 or len(world.areas()) != n or not 1 <= len(links) <= 32:
        raise ValueError("Expected 2..16 rooms and 1..32 portals")
    if set(rooms) != {f"_area{i}" for i in range(n)}:
        raise ValueError("Rooms must be numbered consecutively from zero")
    if any(i < 0 or i >= len(links) for i in closed):
        raise ValueError("Unknown door number")
    doors = bytearray(struct.pack("<4sI", b"DCP2", len(links)))
    planes = {}
    for i, link in enumerate(links):
        a, b = link.areas
        if not (0 <= a < n and 0 < b < n and a != b):
            raise ValueError("Invalid link or link into start room")
        points = np.asarray(link.points-origin, dtype=np.float32)
        if points.shape != (4, 3) or not np.all(np.abs(points) <= 65536):
            raise ValueError("Invalid portal points")
        x, y0, z0 = points.min(axis=0)
        _, y1, z1 = points.max(axis=0)
        corners = {(x, y, z) for y in (y0, y1) for z in (z0, z1)}
        if x <= 2 or len(corners) != 4 or set(map(tuple, points)) != corners:
            raise ValueError("Expected rectangular portal perpendicular to +X")
        for key in ((a, "exit"), (b, "entry")):
            openings = planes.setdefault(key, [])
            for px, low, high, floor, ceiling in openings:
                if x != px or (y0 < high and y1 > low and z0 < ceiling and z1 > floor):
                    raise ValueError("Openings must be disjoint on a common plane")
            openings.append((x, y0, y1, z0, z1))
        doors.extend(struct.pack("<II5fI", a, b, x, y0, y1, z0, z1, int(i in closed)))
    for i in range(1, n):
        if (i, "entry") not in planes:
            raise ValueError("Unreachable room")
        if (i, "exit") in planes and planes[i, "exit"][0][0] <= planes[i, "entry"][0][0]+16:
            raise ValueError("Exit must be more than 16 units beyond entry")
    blobs = [encode_model(rooms[f"_area{i}"], origin) for i in range(n)]
    if indexed or strips or lod or lights is not None:
        blobs = [pack_indexed(blob, strips, lights, lod) for blob in blobs]
    if pvs:
        doors = add_pvs(doors)
    directory.mkdir(parents=True, exist_ok=False)
    for i, blob in enumerate(blobs):
        (directory / f"r{i:02}.bin").write_bytes(blob)
    (directory / "portals.bin").write_bytes(doors)


def fork(stairs=False, facets=False, crowd_hall=False):
    """Two parallel passages, a shared junction and a final chamber."""
    models = []
    links = [(0, 1, 48, 8, 88), (0, 2, 48, -88, -8),
             (1, 3, 160, 8, 88), (2, 3, 160, -88, -8), (3, 4, 272, -80, 80)]
    for i, (start, end, lo, hi, color) in enumerate([
            (-176 if crowd_hall else -64, 48, -96, 96, "476b83"), (48, 160, 0, 96, "428e5a"),
            (48, 160, -96, 0, "aa5031"), (160, 272, -96, 96, "8564a4"),
            (272, 384, -96, 96, "b59342")]):
        faces = []

        def quad(a, b, d, rgb):
            c = tuple(x+y-z for x, y, z in zip(b, d, a))
            vs = " ".join(f"({x} {y} {z} 0 0 0 0 1)" for x, y, z in (a, b, c, d))
            faces.append(f'{{ "rgb/{rgb}" 4 6 {vs} 0 1 2 0 2 3 }}')

        for x in range(start, end, 16):
            for y in range(lo, hi, 16):
                quad((x,y,-48), (x+16,y,-48), (x,y+16,-48), color)
            for y in (lo, hi):
                quad((x,y,-48), (x+16,y,-48), (x,y,80), color)
            quad((x,lo,80), (x+16,lo,80), (x,hi,80), "293544")
        if facets:
            # Sloped hexagonal ceiling lights with a shared interior vertex.
            for x in (start+32, end-32):
                y = (lo+hi)//2
                offsets = [(0,0), (-16,0), (-8,16), (8,16), (16,0), (8,-16), (-8,-16)]
                vs = " ".join(f"({x+u} {y+v} {68+u//4} 0 0 0 0 -1)" for u,v in offsets)
                indices = " ".join(f"0 {j} {j%6+1}" for j in range(1,7))
                faces.append(f'{{ "rgb/f3cf86" 7 18 {vs} {indices} }}')
        if stairs and i == 1:
            heights = [0, 8, 16, 24, 16, 8, 0]
            for j, height in enumerate(heights[1:], 1):
                x = start + j*16
                a, b = sorted((height-48, heights[j-1]-48))
                quad((x,lo,a), (x,hi,a), (x,lo,b), "75402c")
                if height:
                    quad((x,lo,height-48), (x+16,lo,height-48),
                         (x,hi,height-48), "baa479")
        for x in (start, end):
            cursor = lo
            for y0, y1 in sorted((l, h) for a,b,p,l,h in links if i in (a,b) and x == p):
                if cursor < y0:
                    quad((x,cursor,-48), (x,y0,-48), (x,cursor,80), color)
                quad((x,y0,48), (x,y1,48), (x,y0,80), color)
                cursor = y1
            if cursor < hi:
                quad((x,cursor,-48), (x,hi,-48), (x,cursor,80), color)
        models.append(f'model {{ "_area{i}" {len(faces)} ' + " ".join(faces) + " }")
    doors = [f"4 {a} {b} ({x} {l} -48) ({x} {h} -48) ({x} {h} 48) ({x} {l} 48)"
             for a,b,x,l,h in links]
    return ("mapProcFile003 " + " ".join(models) + " interAreaPortals { 5 5 "
            + " ".join(doors) + " }").encode()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--proc", type=Path)
    source.add_argument("--test-corridor", action="store_true")
    source.add_argument("--test-fork", action="store_true")
    parser.add_argument("--crowd-hall", action="store_true", help="extend the test fork and enable the 16/32/64 actor benchmark")
    parser.add_argument("--facets", action="store_true", help="add sloped hexagonal lights to the test fork")
    parser.add_argument("--stairs", action="store_true", help="add steps to the green test passage")
    parser.add_argument("--graph", action="store_true", help="DCP2 directed branch graph")
    parser.add_argument("--indexed", action="store_true", help="DCA2 rooms on a shared 1/16-unit grid")
    parser.add_argument("--strips", action="store_true", help="order DCA2 triangles for strips (implies --indexed)")
    parser.add_argument("--geometry-lod", action="store_true", help="simplify distant tiles and convex fans (implies --indexed)")
    parser.add_argument("--pvs", action="store_true", help="precompute conservative room visibility")
    parser.add_argument("--bake", action="store_true", help="bake the default static light into DCA3")
    parser.add_argument("--light", type=float, nargs=5, action="append",
                        metavar=("X", "Y", "Z", "POWER", "FALLOFF"),
                        help="replace default light with one or more viewer-space lights")
    parser.add_argument("--origin", nargs=3, type=float, default=(0,0,0))
    parser.add_argument("--closed", type=int, action="append", default=[])
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.stairs and not args.test_fork:
        parser.error("--stairs requires --test-fork")
    if args.facets and not args.test_fork:
        parser.error("--facets requires --test-fork")
    if args.crowd_hall and not args.test_fork:
        parser.error("--crowd-hall requires --test-fork")
    if args.proc:
        data = args.proc.read_bytes()
    elif args.test_fork:
        data = fork(args.stairs, args.facets, args.crowd_hall)
    else:
        data = corridor()
    writer = export_graph if args.graph or args.test_fork else export
    lights = args.light or ([(320, 0, 80, 1.35, 24000)] if args.bake else None)
    if any(not np.isfinite(light).all() or max(map(abs, light[:3])) > 65536
           or light[3] < 0 or light[4] <= 0
           for light in lights or []):
        parser.error("Expected finite lights within +/-65536 with nonnegative power and positive falloff")
    writer(data, args.directory, args.origin, args.closed, args.indexed or args.crowd_hall,
           args.strips, lights, args.pvs, args.geometry_lod)
    if args.crowd_hall:
        (args.directory / "scale.flag").touch()
