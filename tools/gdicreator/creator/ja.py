"""Jedi Knight: Jedi Academy, see jedi.py. (c) 2026 Pascal Papara. GPL v3."""
from . import jedi

GAME = jedi.Game("ja", "Jedi Knight: Jedi Academy", "JediAcademy", "JA_DC", "JediAcademyDemo",
                 "https://archive.org/download/jedi-academy/JediAcademyDemo.exe", 195892094,
                 "133e10900229e6f8691f883b03c7e88e9e7f1e7c136d8ee934208846af534df1",
                 "install/license.txt", "gamedata/demo/assets0.pk3", "maps/t1_sour.bsp", "maps/yavin1.bsp")
NAME, fetch, find, list_maps, build, _read = GAME.NAME, GAME.fetch, GAME.find, GAME.list_maps, GAME.build, GAME._read
