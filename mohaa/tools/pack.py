#!/usr/bin/env python3
"""The files the game logic needs, in one small archive for the disc.

  pack.py GAMEFOLDER MAP anims.dat OUT [LOG]    writes OUT/main/pak0.pk3 and anims.dat

LOG: of mohgame with "+set fs_debug 1". The files then lie in the order in which
the game reads them, so the drive does not have to seek.

Without pictures, sounds and movements; of the map only what collision, scripts
and visibility need. anims.dat comes from build/mohaa/bake/mohbake.
The result contains game data: keep it to yourself."""
import os
import re
import shutil
import struct
import sys
import zipfile

from pk3 import Files, clean

TEXTS = ('.scr', '.tik', '.txt', '.st', '.skd', '.fcm', '.cfg')
MASKS = ('textures/common/', 'textures/interior/', 'textures/models/items/', 'textures/sky/')
VERTEX = 44         # drawVert_t
SURFACE = 108       # dsurface_t: type at 8, firstVert and numVerts at 12
PATCH = 2
# in the order the engine reads them; numbers as in version 18
LUMPS = (0, 1, 3, 4, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 23, 24)


def small_map(data):
    """Keeps the lumps of LUMPS, of these only planes in use (every one once) and
    the vertices of curved surfaces."""
    ident, version, checksum = struct.unpack_from('<4sii', data)
    if ident != b'2015' or version != 18:
        raise SystemExit(f'unexpected map: {ident} version {version}')
    count = 28
    lumps = [struct.unpack_from('<ii', data, 12 + 8 * i) for i in range(count)]
    parts = {i: data[lumps[i][0]:lumps[i][0] + lumps[i][1]] for i in LUMPS}
    surfaces, vertices = bytearray(parts[3]), bytearray()
    for at in range(0, len(surfaces), SURFACE):
        kind, first, number = struct.unpack_from('<iii', surfaces, at + 8)
        if kind != PATCH:
            struct.pack_into('<ii', surfaces, at + 12, 0, 0)
            continue
        struct.pack_into('<i', surfaces, at + 12, len(vertices) // VERTEX)
        vertices += parts[4][first * VERTEX:(first + number) * VERTEX]
    parts[3], parts[4] = bytes(surfaces), bytes(vertices)
    planes, numbers = bytearray(), {}
    nodes, sides = bytearray(parts[9]), bytearray(parts[11])
    for lump, size in (nodes, 36), (sides, 12):
        for at in range(0, len(lump), size):
            number, = struct.unpack_from('<i', lump, at)
            plane = parts[1][number * 16:number * 16 + 16]
            if plane not in numbers:
                numbers[plane] = len(numbers)
                planes += plane
            struct.pack_into('<i', lump, at, numbers[plane])
    print(f'planes: {len(parts[1]) // 16} -> {len(numbers)}')
    parts[1], parts[9], parts[11] = bytes(planes), bytes(nodes), bytes(sides)
    table, body, start = [(0, 0)] * count, b'', 12 + 8 * count
    for i in LUMPS:
        table[i] = (start + len(body), len(parts[i]))
        body += parts[i]
    return struct.pack('<4sii', ident, version, checksum) + b''.join(struct.pack('<ii', *t) for t in table) + body


def sound_names(text, files, words):
    """Leaves out the names of sounds that the demo does not have, unless a file
    the game reads mentions them: then their subtitle counts."""
    out, keep, quotes = [], True, 0
    for line in text.decode('latin1').splitlines():
        if quotes % 2 and not re.match(r'\s*alias', line, re.I):      # a subtitle over several lines
            quotes += line.count('"')
            if keep:
                out[-1] += ' ' + line.strip()
            continue
        line = re.sub(r'^\s*//.*', '', line).strip()
        quotes = line.count('"')
        m = re.match(r'\s*alias(?:cache)?\s+(\S+)\s+(\S+)', line, re.I)
        keep = bool(line) and (not m or m[2] in files or m[1].lower() in words)
        if keep:
            out.append(line)
    print(f'names of sounds: {len(out)} lines, {len(text)} -> {sum(map(len, out))} bytes')
    return '\n'.join(out + ['']).encode('latin1')


def main():
    if len(sys.argv) not in (5, 6):
        raise SystemExit(__doc__)
    folder, name, anims, out = sys.argv[1:5]
    files = Files(folder)
    if f'maps/{name}.bsp' not in files:
        raise SystemExit(f'no maps/{name}.bsp below {folder}')
    os.makedirs(f'{out}/main', exist_ok=True)
    shutil.copyfile(anims, f'{out}/main/anims.dat')
    order = {}
    if len(sys.argv) == 6:
        for path in re.findall(r'FS_FOpenFileRead: (.+?) \(found', open(sys.argv[5], encoding='latin1').read()):
            order.setdefault(clean(path), len(order))
    words = set()
    for path in order:
        if path.endswith(('.scr', '.tik', '.txt')) and path in files and not path.startswith('ubersound/'):
            words |= set(re.findall(r'[\w-]+', files.text(path).lower()))
    count = 0
    with zipfile.ZipFile(f'{out}/main/pak0.pk3', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as pack:
        for path in sorted(files.names(''), key=lambda n: order.get(n, len(order))):
            if path.startswith('maps/') and not path.startswith(f'maps/{name}'):
                continue
            if path == f'maps/{name}.bsp':
                data = small_map(files.read(path))
                print(f'{path}: {len(files.read(path))} -> {len(data)} bytes')
            elif path.endswith(TEXTS) or path == f'maps/{name}.pth' or (path.endswith('.tga') and path.startswith(MASKS)):
                data = files.read(path)
                if path.startswith('ubersound/'):
                    data = sound_names(data, files, words)
            else:
                continue
            pack.writestr(zipfile.ZipInfo(path), data, zipfile.ZIP_DEFLATED, 9)
            count += 1
    print(f'{out}/main/pak0.pk3: {count} files, {os.path.getsize(f"{out}/main/pak0.pk3")} bytes')


if __name__ == '__main__':
    main()
