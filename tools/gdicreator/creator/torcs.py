"""TORCS, The Open Racing Car Simulator, from torcs/. The list of the people whose tracks and cars it uses is on the disc.
(c) 2026 Pascal Papara. GPL v3."""

from . import own


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    return own.build("torcs", "TORCS", target, formats, progress, cancelled)
