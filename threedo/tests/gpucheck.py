#!/usr/bin/env python3
"""gpucheck.py LOG OUT.png: what a build with GPUCHECK=n wrote: the picture of the PowerVR, the one it should be, and where they differ."""
import re, sys
from PIL import Image, ImageChops
t = open(sys.argv[1], errors='replace').read()
c = [tuple(map(int, m)) for m in re.findall(r'GPU check \d+: (\d+) of 1000 differ, (\d+) far', t)]
name = sys.argv[1].split('/')[-1]
if not c: print(name, 'nothing was compared'); sys.exit()
print('%-36s %4d pictures: %5.1f %% differ, %5.1f %% far, worst %5.1f %%' % (name[:36], len(c), sum(a for a, b in c) / len(c) / 10, sum(b for a, b in c) / len(c) / 10, max(b for a, b in c) / 10))
rows = {int(y): s for y, s in re.findall(r'GPUPIX (\d+) ([0-9a-f]+)', t)}
if rows and len(sys.argv) > 2:
    h = (max(rows) + 1) // 2; w = max(map(len, rows.values())) // 4; im = [Image.new('RGB', (w, h)) for _ in 'ab']
    for y, s in rows.items():
        for x in range(len(s) // 4): v = int(s[x * 4:x * 4 + 4], 16); im[y // h].putpixel((x, y % h), tuple((v >> k & 31) * 255 // 31 for k in (10, 5, 0)))
    o = Image.new('RGB', (w * 3, h)); o.paste(im[0], (0, 0)); o.paste(im[1], (w, 0)); o.paste(ImageChops.difference(*im), (w * 2, 0)); o.save(sys.argv[2])
