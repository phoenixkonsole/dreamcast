"""Which texture gets how much of the graphics memory. (c) 2026 Pascal Papara, GPL v3

Everything begins small. Then the room goes, step by step, to where one more step shows most: where a texture has something finer to show,
where it is stretched so far that its points can be seen from nearby, and where a lot of the level is covered with it."""
import heapq
import numpy as np

SIZES = (32, 64, 128, 256, 512)
ROOM = 2_950_000                                # what is left of 8 MB with the picture, the lists of triangles and the letters


def bytes_of(size, squeezed=True):
    n = sum(4 ** k for k in range(int(np.log2(size)) + 1))
    return (2048 + 1 + n // 4 if squeezed else n * 2 + 6) + 31 & ~31


def loss(px: np.ndarray) -> dict:
    """What is lost at each size, 0 to 1"""
    from PIL import Image
    im = Image.fromarray(px[..., :3]).resize((512, 512), Image.BICUBIC if max(px.shape[:2]) < 512 else Image.BOX)
    whole = np.asarray(im).astype(np.float32) / 255
    return {s: float(np.sqrt(((np.asarray(im.resize((s, s), Image.BOX).resize((512, 512), Image.BICUBIC)).astype(np.float32) / 255 - whole) ** 2).mean())) for s in SIZES}


def shared(wants: list, room=ROOM, squeezed=True) -> list:
    """wants: (loss, largest size that makes sense, smallest one, [(area in square centimetres, centimetres the texture goes over once)]). Gives back sizes"""
    def gain(w, size):
        lost, _, _, uses = w
        g = 0
        for area, wide in uses:
            point = wide / size                 # a point of the texture against one of the screen, a good step away
            g += np.sqrt(min(area, 4e6)) * np.clip(np.log2(max(point, 1e-6) / .1) / 3, 0, 1)
        return (lost[size] - lost[size * 2]) * g / (bytes_of(size * 2, squeezed) - bytes_of(size, squeezed))
    size = [max(SIZES[0], min(w[2], w[1])) for w in wants]
    used = sum(bytes_of(s, squeezed) for s in size)
    todo = [(-gain(w, s), i) for i, (w, s) in enumerate(zip(wants, size)) if s * 2 <= min(w[1], SIZES[-1])]
    heapq.heapify(todo)
    while todo:
        g, i = heapq.heappop(todo)
        more = bytes_of(size[i] * 2, squeezed) - bytes_of(size[i], squeezed)
        if g >= 0 or used + more > room:        # a smaller one may still fit
            continue
        size[i] *= 2
        used += more
        if size[i] * 2 <= min(wants[i][1], SIZES[-1]):
            heapq.heappush(todo, (-gain(wants[i], size[i]), i))
    return size
