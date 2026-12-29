"""Kingpin: Life of Crime, from the demo for the PC.

(c) 2026 Pascal Papara. Licensed under the GPL v3 like the converter.

The disc holds a program of its own that plays the levels, figures, sounds
and pictures of the demo. The unchanged demo comes from the Internet Archive
straight to the computer of the player, who has to accept the licence in it.
It is only read, never run, and nothing of its programs goes onto the disc.
"""

from __future__ import annotations

import sys

from . import quake2

NAME = "Kingpin"
KEY = "kingpin"
NOTE = b"Kingpin DEMO for Dreamcast. Do not distribute: contains game data of Xatrix and Interplay.\r\n"
SOURCES = ("https://archive.org/download/KingpinLifeOfCrime/KPDEMO.EXE",)
SIZE = 110023168
SHA256 = "2a5511a7f570889938165606ced3f24de0daa718ba1bf7335744122eb0aeb10a"
DATA = "KingpinDemo"
INSIDE = "main/"
LICENCE, FROM = "readme.txt", "SOFTWARE USE LIMITATIONS"
ONE, FULL = "maps/sr1.bsp", "maps/ty1.bsp"
WRONG = "This is the full version of Kingpin. Only the demo works."
TARGET, VOLUME = "Kingpin", "KINGPIN_DC"

_this = sys.modules[__name__]


def fetch(folder: str, accept, progress=lambda part, text: None, line=print, cancelled=lambda: False) -> str:
    """The folder with the data of the demo, downloaded when it is not there yet. accept( licence text ) asks."""
    return quake2.fetch_demo(_this, folder, accept, progress, line, cancelled)


def find(path: str) -> str | None:
    return quake2.find_demo(_this, path)


def list_maps(folder: str) -> list[str]:
    return []           # the levels follow each other


def _read(name: str) -> bytes:
    return quake2.read(_this, name)


def build(source: str, target: str, formats=("gdi", "cdi"), maps=None, progress=lambda part, text: None, line=print,
          cancelled=lambda: False, accept=None) -> list[str]:
    """Makes the images and returns them. source: folder with the demo, "" downloads it and asks accept( licence )"""
    return quake2.build_disc(_this, source, target, formats, progress, line, cancelled, accept)
