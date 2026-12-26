"""Jedi Knight II: Jedi Outcast, see jedi.py. (c) 2026 Pascal Papara. GPL v3."""
from . import jedi

GAME = jedi.Game("jk2", "Jedi Knight II: Jedi Outcast", "JediOutcast", "JK2_DC", "JediOutcastDemo",
                 "https://archive.org/download/jk2demo/jk2demo.exe", 69680101,
                 "d3f8e1807ad6bdb81e6aef678a648017e27d86f341ff778527405ce8d4b80bfb",
                 "disk1/install/license.txt", "disk1/gamedata/demo/assets0.pk3", "maps/demo.bsp", "maps/kejim_post.bsp")
NAME, fetch, find, list_maps, build, _read = GAME.NAME, GAME.fetch, GAME.find, GAME.list_maps, GAME.build, GAME._read
