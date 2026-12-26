"""SPALTZEIT, the shooter in spaltzeit/. The list of the people whose models it uses is on the disc. (c) 2026 Pascal Papara. GPL v3."""

from . import own


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    return own.build("spaltzeit", "Spaltzeit", target, formats, progress, cancelled)
