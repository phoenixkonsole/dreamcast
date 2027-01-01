"""Bumps and fine shadows of a surface, worked into its colours: a console without a second texture shows them at no cost. (c) 2026 Pascal Papara, GPL v3"""
import numpy as np


def height(n: np.ndarray) -> np.ndarray:
    """The surface whose slopes these bumps are (n x n x 3, 0 to 1, red to the right and green down as Unreal has them). It goes on at the edges as the picture does"""
    x, y = n[..., 0] * 2 - 1, n[..., 1] * 2 - 1
    z = np.sqrt(np.clip(1 - x * x - y * y, .05, 1))
    a, b = -x / z, -y / z
    a, b = a - a.mean(), b - b.mean()
    u, v = np.fft.fftfreq(n.shape[1])[None] * 2 * np.pi, np.fft.fftfreq(n.shape[0])[:, None] * 2 * np.pi
    d = u * u + v * v
    d[0, 0] = 1
    f = -1j * (u * np.fft.fft2(a) + v * np.fft.fft2(b)) / d
    f[0, 0] = 0
    return np.fft.ifft2(f).real


def blurred(h: np.ndarray, wide: float) -> np.ndarray:
    u, v = np.fft.fftfreq(h.shape[1])[None], np.fft.fftfreq(h.shape[0])[:, None]
    return np.fft.ifft2(np.fft.fft2(h) * np.exp(-2 * (np.pi * wide) ** 2 * (u * u + v * v))).real


def shade(n: np.ndarray, strong=1.0) -> np.ndarray:
    """How bright each point becomes, 1 on average: what lies deeper than what is around it gets less light, edges get a little more, and a
    soft light from above on the picture shows which way a slope looks. The light of the room itself is not known here, so this stays weak"""
    h, size, out = height(n), len(n), np.zeros(n.shape[:2])
    for part, much in ((1 / 128, .5), (1 / 40, .3), (1 / 14, .2)):
        d = h - blurred(h, size * part)
        out += much * np.tanh(d / (size * part) * 4)
    slope = -(n[..., 1] * 2 - 1) + .4 * (n[..., 0] * 2 - 1)
    out = out * .75 + .22 * (slope - slope.mean())
    g = np.exp(strong * np.clip(out, -.9, .6))
    return g / g.mean()


def worked_in(px: np.ndarray, bumps=None, dark=None) -> np.ndarray:
    """px: the colours (n x n x 4, bytes). bumps, dark: pictures of the same surface as 0 to 1, n x n x 3 and n x n"""
    g = np.ones(px.shape[:2])
    if bumps is not None:
        g = g * shade(bumps)
    if dark is not None:
        g = g * (.35 + .65 * np.clip(dark, 0, 1))
    out = px.copy()
    out[..., :3] = np.clip(px[..., :3] * g[..., None] ** (1 / 1.4) + .5, 0, 255)
    return out
