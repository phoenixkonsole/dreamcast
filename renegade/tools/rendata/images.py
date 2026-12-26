"""Pictures of the game (.dds with DXT1/DXT5, .tga) as height x width x 4 floats."""
import struct

import numpy as np


def dds(data):
    height, width = struct.unpack_from("<II", data, 12)
    kind = data[84:88]
    step = {b"DXT1": 8, b"DXT3": 16, b"DXT5": 16}[kind]
    bh, bw = max(height // 4, 1), max(width // 4, 1)
    raw = np.frombuffer(data, "u1", bh * bw * step, 128).reshape(-1, step)
    colour = raw[:, step - 8:]
    c = colour[:, :4].copy().view("<u2").astype(int)
    rgb = np.stack([(c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31], -1)
    a, b = rgb[:, 0], rgb[:, 1]
    four = (c[:, 0] > c[:, 1])[:, None] | (kind != b"DXT1")
    table = np.stack([a, b, np.where(four, (2 * a + b) / 3, (a + b) / 2), np.where(four, (a + 2 * b) / 3, 0)], 1)
    alpha = np.full((len(raw), 4), 255.0)
    alpha[:, 3] = np.where(four[:, 0], 255, 0)
    bits = np.unpackbits(colour[:, 4:], axis=1, bitorder="little").reshape(-1, 16, 2)
    index = bits[..., 0] + 2 * bits[..., 1]
    row = np.arange(len(raw))[:, None]
    out = np.concatenate([table[row, index], alpha[row, index][..., None]], -1)
    if kind == b"DXT5":
        x, y = raw[:, 0].astype(float), raw[:, 1].astype(float)
        eight = x > y
        levels = [x, y]
        for i in range(1, 7):
            levels.append(np.where(eight, ((7 - i) * x + i * y) / 7, ((5 - i) * x + i * y) / 5 if i < 5 else (0 if i == 5 else 255)))
        bits = np.unpackbits(raw[:, 2:8], axis=1, bitorder="little").reshape(-1, 16, 3)
        out[..., 3] = np.stack(levels, 1)[row, bits @ [1, 2, 4]]
    elif kind == b"DXT3":
        out[..., 3] = np.stack([raw[:, :8] & 15, raw[:, :8] >> 4], -1).reshape(-1, 16) * 17.0
    image = out.reshape(bh, bw, 4, 4, 4).swapaxes(1, 2).reshape(bh * 4, bw * 4, 4)
    return image[:height, :width]


def tga(data):
    skip, _, kind = data[0], data[1], data[2]
    width, height, depth, flags = struct.unpack_from("<HHBB", data, 12)
    n, at = depth // 8, 18 + skip
    if kind == 2 or kind == 3:
        raw = np.frombuffer(data, "u1", width * height * n, at).reshape(height, width, n)
    elif kind == 10:
        out, want = bytearray(), width * height * n
        while len(out) < want:
            head = data[at]
            count = (head & 127) + 1
            if head & 128:
                out += data[at + 1:at + 1 + n] * count
                at += 1 + n
            else:
                out += data[at + 1:at + 1 + n * count]
                at += 1 + n * count
        raw = np.frombuffer(bytes(out[:want]), "u1").reshape(height, width, n)
    else:
        raise ValueError(f"tga type {kind}")
    if n == 1:
        raw = raw.repeat(3, 2)
    if n == 2:
        v = raw.copy().view("<u2")[..., 0]
        raw = np.stack([(v & 31) * 8, (v >> 5 & 31) * 8, (v >> 10 & 31) * 8], -1)
    image = np.full((height, width, 4), 255.0)
    image[..., :3] = raw[..., 2::-1]
    if raw.shape[2] == 4:
        image[..., 3] = raw[..., 3]
    return image if flags & 0x20 else image[::-1]


def load(files, name):
    """name as in the models (.tga); the game prefers the .dds of the same name"""
    name = name.lower()
    stem = name.rsplit(".", 1)[0]
    if stem + ".dds" in files:
        return dds(files.read(stem + ".dds"))
    if stem + ".tga" in files:
        return tga(files.read(stem + ".tga"))
    return None


def resize(image, width, height):
    """by halves, then to the nearest points"""
    while image.shape[0] >= 2 * height and image.shape[0] > 1:
        n = image.shape[0] & ~1
        image = (image[0:n:2] + image[1:n:2]) / 2
    while image.shape[1] >= 2 * width and image.shape[1] > 1:
        n = image.shape[1] & ~1
        image = (image[:, 0:n:2] + image[:, 1:n:2]) / 2
    if image.shape[:2] != (height, width):
        y = np.arange(height) * image.shape[0] // height
        x = np.arange(width) * image.shape[1] // width
        image = image[y][:, x]
    return image
