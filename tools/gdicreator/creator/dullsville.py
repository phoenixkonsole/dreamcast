"""Dullsville Drift, the racing game in dullsville/. (c) 2026 Pascal Papara. GPL v3."""

from . import own


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False) -> list[str]:
    return own.build("dullsville", "DullsvilleDrift", target, formats, progress, cancelled)
