"""Build the viewer's optional RGB565 VQ panel using KOS pvrtex."""
import argparse
from pathlib import Path
import numpy as np
from d3dc.pvr import encode, TexturePolicy


def panel():
    y, x = np.indices((64, 64))
    u, v = np.minimum(x, 63-x), np.minimum(y, 63-y)
    edge = np.minimum(u, v)
    value = 24 + ((x*13+y*71+x*y) % 4)
    value[edge == 0] = 9
    value[edge == 1] = 31
    value[(u >= 4) & (u <= 6) & (v >= 4) & (v <= 6)] = 12
    value[(u < 17) & (v >= 23) & (v % 3 == 0)] = 17
    rgb = value*8
    return np.stack((rgb, rgb, rgb, np.full_like(x, 255)), axis=-1)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output")
    parser.add_argument("--size", type=int, choices=(64, 128, 256, 512), default=64)
    parser.add_argument("--mipmaps", action="store_true")
    parser.add_argument("--room-panels", type=int, choices=range(1, 17),
                        help="also create this many tinted rNN.dt panels beside the output")
    args = parser.parse_args()
    scale = args.size // 64
    pixels = panel().repeat(scale, axis=0).repeat(scale, axis=1)
    print(encode(pixels, args.output, "diffuse", TexturePolicy(max_diffuse=args.size),
                 mipmaps=args.mipmaps))
    for room in range(args.room_panels or 0):
        tinted = pixels.copy()
        tinted[:, :, room % 3] = tinted[:, :, room % 3] * (5 + room // 3) // 11
        path = Path(args.output).with_name(f"r{room:02d}.dt")
        print(encode(tinted, str(path), "diffuse", TexturePolicy(max_diffuse=args.size),
                     mipmaps=args.mipmaps))
