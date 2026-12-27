"""4 bits a sample, reckoned exactly as the sound chip of the console does it. (c) 2026 Pascal Papara. GPL v3.

The usual encoders let one step be larger than 32767, the chip does not: after a loud beginning it is somewhere else than the encoder thinks,
stays there to the end of the sound, and the jump back to silence cracks. Here all sounds are done side by side, a sample of each at a time."""
import numpy as np

NEXT = np.array([230, 230, 230, 230, 307, 409, 512, 614])
REST = 0x80                                        # up and down again: silence. 0 would go up and up


def encode(many, size=32):
    """many: arrays of samples from -1 to 1 -> bytes of each, filled up to a multiple of size"""
    out = [None] * len(many)
    order = sorted(range(len(many)), key=lambda i: -len(many[i]))
    for at in range(0, len(order), 256):
        part = order[at:at + 256]
        for i, b in zip(part, _side_by_side([many[i] for i in part], size)):
            out[i] = b
    return out


def _side_by_side(many, size):
    long = np.array([len(a) for a in many])        # the longest first
    n = int(long[0]) if len(long) else 0
    a = np.zeros((n, len(many)), np.int32)
    for k, x in enumerate(many):
        a[:len(x), k] = np.clip(np.asarray(x) * 32767, -32768, 32767)
    code = np.zeros((n + (n & 1), len(many)), np.uint8)
    left = np.searchsorted(-long, -np.arange(n), side="left") if n else ()
    at, step = np.zeros(len(many), np.int64), np.full(len(many), 127, np.int64)
    for t in range(n):
        w = left[t]
        p, s = at[:w], step[:w]
        d = a[t, :w] - p
        q = np.minimum(np.abs(d) * 4 // s, 7)
        while True:
            far = s * (2 * q + 1) >> 3
            over = far > 32767
            if not over.any():
                break
            q = q - over
        down = d < 0
        at[:w] = np.clip(np.where(down, p - far, p + far), -32768, 32767)
        step[:w] = np.clip(s * NEXT[q] >> 8, 127, 24576)
        code[t, :w] = q | down * 8
    for k, l in enumerate(long):
        if l & 1:
            code[l, k] = 8
        b = (code[0:l + (l & 1):2, k] | code[1:l + (l & 1):2, k] << 4).tobytes()
        yield b + bytes([REST]) * (-len(b) % size)


def decode(b, clip=True):
    """as the chip does it; clip=False: as other programs do"""
    p, s, out = 0, 127, []
    for c in b:
        for q in (c & 15, c >> 4):
            far = s * (2 * (q & 7) + 1) >> 3
            if clip:
                far = min(far, 32767)
            p = max(min(p - far if q & 8 else p + far, 32767), -32768)
            s = max(min(s * int(NEXT[q & 7]) >> 8, 24576), 127)
            out.append(p)
    return np.array(out)
