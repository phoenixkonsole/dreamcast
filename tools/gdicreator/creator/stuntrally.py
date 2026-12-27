"""Stunt Rally, the port in stuntrally/. The list of the people whose cars, tracks and sounds it uses is on the disc. (c) 2026 Pascal Papara. GPL v3."""

from . import own


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    return own.build("stuntrally", "StuntRally", target, formats, progress, cancelled)
