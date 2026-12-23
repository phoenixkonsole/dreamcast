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


def material_table(count):
    return b"DCM1" + bytes(value for i in range(16)
                           for value in (i, i+16 if i<count else i))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output")
    parser.add_argument("--size", type=int, choices=(64, 128, 256, 512), default=64)
    parser.add_argument("--mipmaps", action="store_true")
    parser.add_argument("--room-panels", type=int, choices=range(1, 17),
                        help="also create this many tinted rNN.dt panels beside the output")
    parser.add_argument("--lod-size", type=int, choices=(64, 128, 256),
                        help="also export smaller distant panels and mats.bin")
    args = parser.parse_args()
    if args.lod_size and (not args.room_panels or args.lod_size >= args.size):
        parser.error("--lod-size requires --room-panels and must be smaller than --size")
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
        if args.lod_size:
            step = args.size // args.lod_size
            small = tinted[::step, ::step].copy()
            far = path.with_name(f"r{room+16:02d}.dt")
            print(encode(small, str(far), "diffuse", TexturePolicy(max_diffuse=args.lod_size),
                         mipmaps=args.mipmaps))
    if args.lod_size:
        Path(args.output).with_name("mats.bin").write_bytes(material_table(args.room_panels))
