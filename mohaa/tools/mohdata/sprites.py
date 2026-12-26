"""Small pictures for smoke, sparks, bullet holes, letters and displays: two
pages of 256 x 256 with a palette each, and the texts of the effects."""
import io
import os
import re
import struct

import numpy as np
from PIL import Image

from . import pk3, skel
from .figures import name_hash
from .pvrtex import twiddle_order

SIZE = 256
KINDS = {'opaque': 0, 'test': 0, 'blend': 0, 'add': 1, 'filter': 2}
FACE, BEAM = 0, 1
FONT = 'facfont-20'
SURFACES = 'paper wood metal stone dirt grass mud water glass sand foliage snow carpet'.split()
EFFECTS = [f'bh_{s}_{h}' for s in SURFACES + ['human_uniform'] for h in ('lite', 'hard')] + \
          [f'grenexp_{s}' for s in ['base', 'gravel'] + SURFACES] + ['bazookaexp_base']
HOLES = [f'bhole_{s}' for s in ('snow', 'carpet', 'glass', 'mud', 'dirt', 'grill', 'grass', 'stone', 'paper', 'wood', 'metal')] + ['blastmark']
# largest side on the page, where it is not 32
SIZES = {'gren_boom': 64, 'muzsprite': 64, 'fire_ring2': 32, 'corona_util': 32, 'tracer': 64, 'blastmark': 64, 'air_explosion': 16,
         'oceanspray': 16, 'bh_ocean_plume': 16, 'waterplume': 16, 'water_g': 16, 'cardboard_light': 16, 'smokeswirl': 16, 'explosed': 16}
HUD = {'compassback': 64, 'compassface': 64, 'compassneedle': 64, 'compassobjarrow': 64, 'compassobjball': 8, 'healthback': 64, 'healthmeter': 64,
       'crosshair': 16, 'clip_pistol': 32, 'clip_rifle': 64, 'clip_bazooka': 64, 'clip_panzerschreck': 64, 'clip_fraggrenade': 32,
       'clip_steilhandgranate': 32, 'clip_shotgun': 32}
MENU = {'checkbox_checked': 16, 'checkbox_unchecked': 16}
PARTY = ('compassneedle', 'crosshair')      # all that sys/moh_party.cpp shows of these


def load(files, name):
    base = re.sub(r'\.\w+$', '', name)
    for end in ('.tga', '.jpg'):
        if base + end in files:
            return Image.open(io.BytesIO(files.read(base + end))).convert('RGBA')
    return None


def smaller(image, most):
    """Colours of invisible points must not bleed in."""
    w, h = image.size
    while max(w, h) > most:
        w, h = max(1, w // 2), max(1, h // 2)
    a = np.asarray(image, np.float32)
    if (w, h) == image.size:
        return a
    f = np.concatenate([a[..., :3] * a[..., 3:], a[..., 3:]], -1)
    sy, sx = np.arange(h + 1) * f.shape[0] // h, np.arange(w + 1) * f.shape[1] // w
    f = np.add.reduceat(np.add.reduceat(f, sy[:-1], 0), sx[:-1], 1) / (np.diff(sy)[:, None, None] * np.diff(sx)[None, :, None])
    return np.concatenate([f[..., :3] / np.maximum(f[..., 3:], 1), f[..., 3:]], -1)


class Page:
    def __init__(self):
        self.pieces, self.known = [], {}

    def add(self, pixels):
        key = pixels.shape, pixels.tobytes()
        if key not in self.known:
            self.known[key] = len(self.pieces)
            self.pieces.append(pixels)
        return self.known[key]

    def pack(self):
        """The highest pieces first, each where it lies lowest; one point between them repeats the edge."""
        canvas, places = np.zeros((SIZE, SIZE, 4), np.float32), [None] * len(self.pieces)
        top = np.zeros(SIZE, int)
        for i in sorted(range(len(self.pieces)), key=lambda i: (-self.pieces[i].shape[0], -self.pieces[i].shape[1])):
            p = np.pad(self.pieces[i], ((1, 1), (1, 1), (0, 0)), 'edge')
            h, w = p.shape[:2]
            y, x = min((top[x:x + w].max(), x) for x in range(SIZE - w + 1))
            if y + h > SIZE:
                raise ValueError('the small pictures need more than one page')
            canvas[y:y + h, x:x + w] = p
            places[i] = (x + 1, y + 1, w - 2, h - 2)
            top[x:x + w] = y + h
        self.used = top.max()
        return canvas, places


def reduce(canvas):
    """256 colours with transparency. Invisible points weigh nothing."""
    flat = canvas.reshape(-1, 4)
    points = np.concatenate([flat[:, :3] * flat[:, 3:] / 255, flat[:, 3:] * 1.5], 1).round()
    unique, inverse, weight = np.unique(points, axis=0, return_inverse=True, return_counts=True)
    inverse, weight = inverse.reshape(-1), np.sqrt(weight)
    order = np.lexsort(unique.T)
    codes = unique[order[np.linspace(0, len(order) - 1, 256).astype(int)]].copy()
    for _ in range(14):
        far = ((unique ** 2).sum(1)[:, None] - 2 * unique @ codes.T + (codes ** 2).sum(1))
        near = far.argmin(1)
        total = np.bincount(near, weight, 256)
        for k in range(4):
            codes[:, k] = np.where(total > 0, np.bincount(near, weight * unique[:, k], 256) / np.maximum(total, 1e-9), codes[:, k])
        empty = np.flatnonzero(total == 0)
        codes[empty] = unique[np.argsort(-far[np.arange(len(unique)), near] * weight)[:len(empty)]]
    codes[0] = 0
    near = ((unique ** 2).sum(1)[:, None] - 2 * unique @ codes.T + (codes ** 2).sum(1)).argmin(1)
    alpha = np.clip(codes[:, 3] / 1.5, 0, 255)
    rgb = np.clip(codes[:, :3] * 255 / np.maximum(alpha[:, None], 1), 0, 255).round().astype(np.uint32)
    palette = alpha.round().astype(np.uint32) << 24 | rgb[:, 0] << 16 | rgb[:, 1] << 8 | rgb[:, 2]
    data = np.empty(SIZE * SIZE, np.uint8)
    data[twiddle_order(SIZE)] = near[inverse].reshape(SIZE, SIZE)
    return palette.astype('<u4').tobytes(), data.tobytes()


def commands(files, name, everything):
    """What the players see of an effect: one command per line."""
    out, inside, where = [], False, []
    pending = ''
    for line in files.text(name).splitlines():
        line = re.sub(r'(^|\s)//.*', '', line).strip()
        if '/*' in line:
            break
        for part in re.findall(r'[{}]|[^{}]+', line):
            words = part.lower().split()
            if not words:
                continue
            if words[0] == '{':
                where.append(pending)
            elif words[0] == '}':
                where = where[:-1]
            else:
                pending = words[0]
                if 'client' not in where or ('init' not in where and 'idle' not in where):
                    continue
                if 'idle' in where and not inside and words[0] in ('enter', 'entry', 'first', '0'):
                    words = words[1:]
                if words[0] == '(':
                    inside = True
                if words[0] in ('sfx', 'delayedsfx') or inside or ('idle' in where and words[0] not in ('cache', 'exit')):
                    out.append(' '.join(words))
                if words[0] == ')':
                    inside = False
    return out if everything or any(w.startswith(('sfx', 'originspawn', 'tagspawn')) for w in out) else []


def shape(files, name):
    """A model as a picture: its shader, length and width, and which way it lies."""
    tik = pk3.parse_tik(files, name)
    meshes = [m for m in tik['meshes'] if m in files and files.read(m)[:4] == b'SKMD']
    if not meshes or 'dummy' in meshes[0]:
        return None
    surface, _, points = skel.read_skd(files.read(meshes[0]))[1][0]
    pos = np.array([p[2][0][2:] for p in points])[:, [2, 0, 1]] * tik['scale']
    uv = np.array([p[1] for p in points])
    size = np.ptp(pos, 0)
    shader = tik['surfaces'].get(surface.lower()) or tik['surfaces'].get('all') or surface
    beam = any(w in meshes[0] for w in ('beam', 'muzzleflash')) and not any(w in meshes[0] for w in ('ibeam', 'woodbeams'))
    turn = [float(((pos[:, 0] - pos[:, 0].mean()) * (uv[:, k] - uv[:, k].mean())).sum()) for k in (0, 1)]
    long, wide = sorted(size)[:0:-1]
    middle = float(pos[:, 0].max() + pos[:, 0].min()) / 2 if beam else 0.0
    if beam:
        long, wide = size[0], max(size[1:])
    return shader, float(long), float(wide), middle, beam, turn


def build(files, log, textures, party=False):
    loaded = {pk3.clean(m) for m in re.findall(r'FS_FOpenFileRead: (\S+\.(?:tik|txt)) ', log)}
    texts, wanted = {}, set(HOLES) | {'tracer'}
    for name in EFFECTS:
        path = f'models/fx/{name}.tik'
        if path in files:
            texts[path] = commands(files, path, True)
    todo = sorted(set(texts) | {p for p in loaded if p in files})
    while todo:
        path = todo.pop()
        for line in texts.get(path) or files.text(path).splitlines():
            m = re.match(r'\s*model\s+(.+)', re.sub(r'(^|\s)//.*', '', line).lower())
            for model in m[1].split() if m else ():
                if model in wanted or model in texts:
                    continue
                if model.endswith('.tik') and model in files:
                    text = commands(files, model, False)
                    if text:
                        texts[model] = text
                        todo.append(model)
                        continue
                wanted.add(model)
    pages, entries, missing = [Page(), Page()], [], []

    def enter(page, name, images, rate, kind, look, half):
        for i, pixels in enumerate(images):
            entries.append([name_hash(name), page, kind, len(images) - i, rate, pages[page].add(pixels), look, *half])

    for name in sorted(wanted):
        look, half, turn, picture = FACE, None, None, re.sub(r'\.spr$', '', name)
        if name.endswith('.tik'):
            found = shape(files, name) if name in files else None
            if not found:
                missing.append(name)
                continue
            picture, long, wide, middle, beam, turn = found
            half, look = (long / 2, wide / 2, middle), BEAM if beam else FACE
        shader = textures.shaders.get(pk3.clean(picture))
        images = [load(files, f) for f in (shader.frames if shader and shader.frames else [shader.image if shader and shader.image else picture])]
        if None in images:
            missing.append(name)
            continue
        kind = KINDS[shader.alpha] if shader else 0
        half = half or (*(s / 2 * (shader.scale if shader else 1) for s in images[0].size), 0.0)
        most = SIZES.get(picture, 16 if name.startswith('bhole') else 32) if look == BEAM or not name.endswith('.tik') else 8
        if name.startswith('models/ammo'):
            most = 8
        step = -(-len(images) // 4)        # four steps of a movement are enough
        images = images[::step]
        pixels = [smaller(i, most) for i in images]
        if look == BEAM and abs(turn[1]) > abs(turn[0]):
            pixels = [p.transpose(1, 0, 2) for p in pixels]
            turn = turn[::-1]
        if look == BEAM and turn[0] < 0:
            pixels = [p[:, ::-1] for p in pixels]
        enter(0, name, pixels, max(1, round(shader.rate / step)) if shader and shader.frames else 0, kind, look, half)
    for folder, names in ('textures/hud/', HUD), ('textures/mohmenu/', MENU):
        for name, most in names.items():
            if party and name not in PARTY:
                continue
            image = load(files, folder + name)
            if image is None:
                missing.append(folder + name)
                continue
            enter(1, name, [smaller(image, most)], 0, 0, FACE, (*(s / 2 for s in image.size), 0.0))
    # the overlay of the scope is the same in all corners
    enter(1, 'zoomoverlay', [smaller(load(files, 'textures/hud/zoomoverlay'), 64)], 0, 0, FACE, (128.0, 128.0, 0.0))
    enter(1, 'white', [np.full((4, 4, 4), 255, np.float32)], 0, 0, FACE, (4.0, 4.0, 0.0))

    text = files.text(f'fonts/{FONT}.ritualfont')
    number = lambda part: [float(v) for v in re.findall(r'-?\d+(?:\.\d+)?', part)]
    order = [int(v) for v in number(re.search(r'indirections\s*\{(.*?)\}', text, re.S)[1])]
    boxes = number(text[text.index('locations'):])
    sheet = np.asarray(load(files, f'gfx/fonts/{FONT}'), np.float32)
    letters = []
    for n in range(len(boxes) // 4):
        x, y, w, h = (int(round(v)) for v in boxes[4 * n:4 * n + 4])
        letters.append(pages[1].add(sheet[y:y + h, x:x + w]) if w and h else -1)

    first, palettes, places = len(textures.info), [], []
    for page in pages:
        canvas, where = page.pack()
        palette, data = reduce(canvas)
        palettes.append(palette)
        places.append(where)
        textures.add_ready(data, SIZE, len(palettes) - 1)
        print(f'small pictures: {len(where)}, {page.used} of {SIZE} lines')
    table = b''.join(struct.pack('<I4B4H2B2x3f', hash, page, kind, frames, rate, *places[page][piece], look, 0, *half)
                     for hash, page, kind, frames, rate, piece, look, *half in entries)
    font = b''.join(struct.pack('<4B', *(places[1][letters[k]] if 0 <= k < len(letters) and letters[k] >= 0 else (0, 0, 0, 0))) for k in order)
    script = b''.join(struct.pack('>I', name_hash(name)).hex().encode() + b'\n' + '\n'.join(lines).encode() + b'\n\n' for name, lines in sorted(texts.items()) if lines)
    print(f'effects: {len(texts)}, {len(script)} bytes, {len(entries)} pictures;', 'no picture:', ' '.join(missing))
    return [('SPRT', table), ('PALT', b''.join(palettes)), ('FONT', font), ('EFFT', script + bytes(1)), ('SPAG', struct.pack('<I', first))]


def screen(files, *parts, logo=None):
    """A picture of 640 x 480 for the screen: names below textures/mohmenu/ and how far from the left, the last one lies on top."""
    canvas = Image.new('RGB', (640, 480))
    for part, x in parts:
        canvas.paste(load(files, 'textures/mohmenu/' + part).convert('RGB'), (x, 0))
    if logo:
        logo = load(files, 'textures/mohmenu/' + logo)
        canvas.paste(logo.convert('RGB'), (76, 126), logo.getchannel('A'))
    return canvas


def photo(files, name):
    """The square picture of a map for several players, over the whole screen"""
    return load(files, 'textures/mohmenu/' + name).convert('RGB').resize((640, 480), Image.LANCZOS)


def save_screen(image, path):
    p = np.asarray(image).astype(np.uint16)
    with open(path, 'wb') as f:
        f.write((p[..., 0] >> 3 << 11 | p[..., 1] >> 2 << 5 | p[..., 2] >> 3).astype('<u2').tobytes())
