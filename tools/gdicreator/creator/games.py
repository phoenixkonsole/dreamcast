"""The other games. The creator knows them by the folder with their data.

(c) 2026 Pascal Papara. Licensed under the GPL v3.

A game is a module with
  NAME                      for the player
  find(folder)              the folder with the data at or below the given one, or None
  list_maps(folder)         what the player can choose, "folder/name"
  build(source, target, formats, maps, progress, line, cancelled)
                            maps: chosen ones or None for all; returns the images
"""

from __future__ import annotations

from . import avp, cd32, crazytaxi3, cromag, descent3, et, ja, jaguar, jk2, kingpin, megadrive, mohaa, neogeo, nintendont, purereality, pcecd, playstation, quake2, racer, redline, renegade, rtcw, sam, saturn, sodium, sonicheroes, spearhead, speeddreams, threedo

GAMES = (saturn, playstation, sam, descent3, quake2, kingpin, rtcw, et, renegade, mohaa, spearhead, jk2, ja, avp, crazytaxi3, sonicheroes, sodium, redline, racer, speeddreams, cromag, neogeo, nintendont, purereality, pcecd, megadrive, jaguar, cd32, threedo)


def detect(path: str):
    """the module of the game and the folder with its data, or the file; None for Doom 3 and The Dark Mod"""
    for game in GAMES:
        found = game.find(path)
        if found:
            return game, found
    return None, path
