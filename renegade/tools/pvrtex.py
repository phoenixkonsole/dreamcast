"""Textures for the PowerVR2: twiddled, vector quantised (2x2 blocks, 256
codes), with or without mipmaps."""
import numpy as np

RGB565, ARGB1555, ARGB4444 = 1, 0, 2


def twiddle_order(size):
    """Position in the twiddled order of every (y, x) of a square."""
    y, x = np.mgrid[0:size, 0:size]
    out = np.zeros((size, size), np.int64)
    for bit in range(size.bit_length() - 1):
        out |= ((y >> bit) & 1) << (2 * bit) | ((x >> bit) & 1) << (2 * bit + 1)
    return out


def pack(rgba, kind):
    c = np.clip(np.rint(rgba), 0, 255).astype(np.uint32)
    r, g, b, a = c[..., 0], c[..., 1], c[..., 2], c[..., 3]
    if kind == RGB565:
        v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
    elif kind == ARGB1555:
        v = (a >= 128).astype(np.uint32) << 15 | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3
    else:
        v = (a >> 4) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4
    return v.astype('<u2')


def halve(image, test):
    h, w = image.shape[:2]
    q = image.reshape(h // 2, 2, w // 2, 2, 4)
    a = q[..., 3:]
    weight = a.sum((1, 3))
    # colours of transparent texels must not bleed in
    rgb = np.where(weight > 0, (q[..., :3] * a).sum((1, 3)) / np.maximum(weight, 1), q[..., :3].mean((1, 3)))
    alpha = weight / 4
    if test:
        alpha = np.clip(alpha * 1.35, 0, 255)      # leaves must not vanish far away
    return np.concatenate([rgb, alpha], -1)


def kmeans(blocks, count=256, rounds=8):
    unique, inverse, weight = np.unique(blocks.round().astype(np.int16), axis=0, return_inverse=True, return_counts=True)
    inverse = inverse.reshape(-1)
    if len(unique) <= count:
        return np.concatenate([unique, np.zeros((count - len(unique), blocks.shape[1]))]).astype(np.float32), inverse
    points = unique.astype(np.float32)
    order = np.argsort(points @ np.linalg.svd(points - points.mean(0), full_matrices=False)[2][0])
    codes = points[order[np.linspace(0, len(order) - 1, count).astype(int)]].copy()
    square = (points ** 2).sum(1)
    for _ in range(rounds):
        distance = square[:, None] - 2 * points @ codes.T + (codes ** 2).sum(1)
        near = distance.argmin(1)
        total = np.bincount(near, weight, count)
        for k in range(points.shape[1]):
            codes[:, k] = np.where(total > 0, np.bincount(near, weight * points[:, k], count) / np.maximum(total, 1), codes[:, k])
        empty = np.flatnonzero(total == 0)
        if len(empty):
            worst = np.argsort(-distance[np.arange(len(points)), near] * weight)[:len(empty)]
            codes[empty] = points[worst]
    near = (square[:, None] - 2 * points @ codes.T + (codes ** 2).sum(1)).argmin(1)
    return codes, near[inverse]


def encode(image, kind, mipmaps=True, holes=False):
    """image: size x size x 4 floats. Codebook of 2048 bytes, then the indices."""
    size = image.shape[0]
    assert image.shape == (size, size, 4) and size & (size - 1) == 0 and size >= 8
    levels = [image]
    while mipmaps and levels[-1].shape[0] > 1:
        levels.append(halve(levels[-1], holes))
    blocks = []
    for level in reversed(levels):
        n = level.shape[0]
        if n == 1:
            blocks.append(np.broadcast_to(level[0, 0], (1, 4, 4)).reshape(1, 16))
            continue
        # texels of a block in twiddled order: (0,0) (1,0) (0,1) (1,1) as (y,x)
        cell = np.stack([level[0::2, 0::2], level[1::2, 0::2], level[0::2, 1::2], level[1::2, 1::2]], 2)
        flat = np.empty(((n // 2) ** 2, 16))
        flat[twiddle_order(n // 2).reshape(-1) if n > 2 else [0]] = cell.reshape(-1, 16)
        blocks.append(flat)
    codes, index = kmeans(np.concatenate(blocks))
    book = pack(codes.reshape(256, 4, 4), kind)
    return book.tobytes() + index.astype(np.uint8).tobytes()
