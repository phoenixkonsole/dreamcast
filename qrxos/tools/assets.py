#!/usr/bin/env python3
"""Fonts, wallpapers and icons of QRX OS One for the Dreamcast.

  assets.py OUTDIR [QRXOSONE]
OUTDIR/fonts.bin          the four fonts, 4 bits of coverage per pixel (kernel/draw.c)
OUTDIR/Wallpapers/*.565   640 x 480 RGB565, dithered
OUTDIR/icons.bin          40 x 40 ARGB4444 desktop icons

QRXOSONE is a checkout of phoenixkonsole/qrxosone; its tools/armithlon/desktop/gen-assets.py draws the
wallpapers and the icons of QRX OS One, here at the Dreamcast's size. Needs Pillow, numpy, fonts-inter
and fonts-dejavu-core.
"""
import os
import struct
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

INTER = os.environ.get('QRX_FONT_DIR', '/usr/share/fonts/opentype/inter')
MONO = os.environ.get('QRX_MONO', '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf')
CHARS = list(range(32, 127)) + list(range(160, 256))        # Latin-1


def font(path, size, cell=0, height=0):
    """header: height, baseline; per glyph: advance, x offset, width; then rows of nibbles"""
    f = ImageFont.truetype(path, size)
    asc, desc = f.getmetrics()
    h = height or asc + desc
    base = asc if not height else asc - (asc + desc - height) // 2 - 1
    glyphs, bits, off = [], bytearray(), 0
    for c in range(256):
        if c not in CHARS:
            glyphs.append((0, 0, 0, 0))
            continue
        ch = chr(c)
        adv = cell or max(1, round(f.getlength(ch)))
        img = Image.new('L', (adv + 8, h), 0)
        ImageDraw.Draw(img).text((4, base), ch, font=f, fill=255, anchor='ls')
        a = np.asarray(img).astype(np.int32)
        cols = np.nonzero(a.max(axis=0) > 24)[0]
        x0, x1 = (cols[0], cols[-1] + 1) if len(cols) else (4, 4)
        w = int(x1 - x0)
        a = np.clip((a[:, x0:x1] * 15 + 127) // 255 * 1, 0, 15).astype(np.uint8)
        row = (w + 1) // 2
        glyphs.append((len(bits), adv, int(x0) - 4, w))
        for y in range(h):
            for x in range(row):
                hi = a[y, 2 * x]
                lo = a[y, 2 * x + 1] if 2 * x + 1 < w else 0
                bits.append(int(hi) << 4 | int(lo))
    out = struct.pack('<HHI', h, base, len(bits))
    for o, adv, xo, w in glyphs:
        out += struct.pack('<HBbB', o, adv, xo, w)
    return out + bytes(bits) + b'\0' * (-(len(out) + len(bits)) % 4)


def dither565(img):
    a = np.asarray(img.convert('RGB')).astype(np.float32)
    bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.float32) / 16 - 0.47
    h, w, _ = a.shape
    d = np.tile(bayer, (h // 4 + 1, w // 4 + 1))[:h, :w]
    r = np.clip(a[..., 0] + d * 8, 0, 255).astype(np.uint16) >> 3
    g = np.clip(a[..., 1] + d * 4, 0, 255).astype(np.uint16) >> 2
    b = np.clip(a[..., 2] + d * 8, 0, 255).astype(np.uint16) >> 3
    return (r << 11 | g << 5 | b).astype('<u2').tobytes()


def main():
    out = sys.argv[1]
    os.makedirs(os.path.join(out, 'Wallpapers'), exist_ok=True)
    with open(os.path.join(out, 'fonts.bin'), 'wb') as f:
        for data in (font(INTER + '/Inter-Medium.otf', 12), font(INTER + '/Inter-Bold.otf', 12),
                     font(MONO, 11, cell=7, height=13), font(MONO, 13, cell=8, height=16)):
            f.write(struct.pack('<I', len(data)) + data)
    if len(sys.argv) < 3:
        return
    gen = os.path.join(sys.argv[2], 'tools/armithlon/desktop/gen-assets.py')
    raw = os.path.join(out, 'raw')
    env = dict(os.environ, QRX_ASSET_SIZES='640x480')
    subprocess.run([sys.executable, gen, raw], check=True, env=env, stdout=subprocess.DEVNULL)
    for name in ('Convergence', 'Horizon', 'Aurora'):
        d = open(os.path.join(raw, 'Wallpapers', f'{name}-640x480.qrxwp'), 'rb').read()
        head = len(d) - 640 * 480 * 3
        with open(os.path.join(out, 'Wallpapers', name + '.565'), 'wb') as f:
            f.write(dither565(Image.frombytes('RGB', (640, 480), d[head:])))
    themes = os.path.join(raw, 'Icons')
    theme = 'qrx' if os.path.isdir(os.path.join(themes, 'qrx')) else sorted(os.listdir(themes))[0]
    with open(os.path.join(out, 'icons.bin'), 'wb') as f:
        kinds = sorted(n[:-5] for n in os.listdir(os.path.join(themes, theme)) if n.endswith('.argb'))
        f.write(struct.pack('<I', len(kinds)))
        for k in kinds:
            d = open(os.path.join(themes, theme, k + '.argb'), 'rb').read()
            for fmt in ('>', '<'):
                w, h = struct.unpack(fmt + 'II', d[4:12]) if len(d) - 12 == struct.unpack(fmt + 'I', d[4:8])[0] ** 2 * 4 else (0, 0)
                if w:
                    break
            if not w:
                w = h = round(((len(d) - 8) / 4) ** 0.5)
            a = np.frombuffer(d[-w * h * 4:], np.uint8).reshape(h, w, 4)
            img = Image.fromarray(a[..., [1, 2, 3, 0]].copy(), 'RGBA').resize((40, 40), Image.LANCZOS)
            p = np.asarray(img).astype(np.uint16) >> 4
            f.write(k.encode().ljust(16, b'\0')[:16])
            f.write((p[..., 3] << 12 | p[..., 0] << 8 | p[..., 1] << 4 | p[..., 2]).astype('<u2').tobytes())
        print('icons:', ' '.join(kinds))


main()
