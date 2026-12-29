#!/usr/bin/env python3
"""Medal of Honor: Allied Assault -> Dreamcast.

    PYTHONPATH=mohaa/tools python3 -m mohdata.make DATA OUT

DATA is the folder with YOUR .pk3 archives of the demo, either the one for a
single player or the one of Spearhead for several (then games.txt offers its
two maps, sys/moh_dc.cpp). The output contains
data of the game: keep it to yourself, it is not in this repository.

Needs Python 3 with numpy, Pillow and miniaudio. Format of the files: mohaa/docs/FORMAT.md
"""
import concurrent.futures
import multiprocessing
import os
import re
import sys

# one process per core: no further threads inside of them
os.environ.setdefault('OPENBLAS_NUM_THREADS', '1')

from . import anims, convert, looks, pack, pk3, sounds, sprites, streams

LEVEL = 'm3l3'
FILES = ('title.565', 'briefing.565', 'map.dat', 'map.tex', 'sounds.dat', 'streams.dat', 'main/pak0.pk3', 'main/anims.dat')
HERE = os.path.dirname(os.path.abspath(__file__))
NAMES = os.path.join(HERE, LEVEL + '.txt')

# Spearhead: map, its picture, title in the menu. The folder of a map on the disc is its name with - for /
SPEARHEAD = (('dm/mp_malta_dm', 'dmloading/mp_malta_dm', 'Malta'),
             ('obj/mp_druckkammern_tow', 'objloading/mp_druckkammern_tow', 'Druckkammern'))
GAMES = (('kind', 1, 'Free for all'), ('kind', 2, 'Team match'), ('kind', 5, 'Tug of war'),
         ('set', 'com_target_game', 1), ('set', 'com_target_demo', 1), ('set', 'timelimit', 10), ('set', 'fraglimit', 20))
PER_MAP = ('briefing.565', 'map.dat', 'map.tex', 'sounds.dat')
SPEARHEAD_FILES = ('title.565', 'games.txt', 'streams.dat', 'main/pak0.pk3', 'main/anims.dat',
                   *(f'{level.replace("/", "-")}/{name}' for level, _, _ in SPEARHEAD for name in PER_MAP))


def unused(path):
    """Figures nobody can choose, and the weapons of the British and the Russians, whom only their own figures would get.
    And the officers of the film at the end of Druckkammern, see changed()"""
    return bool(re.match(r'models/player/(?!(american_army|german_wehrmacht_soldier)(_fps)?\.tik)[^/]*\.tik', path) or
                re.match(r'models/human/german_(waffenss_officer|misc_worker|wehrmact_officer|elite_gestapo|wehrmact_colonel|elite_sentry)\.tik', path) or
                re.match(r'models/(weapons|projectiles|fx|ammo)/.*(enfield|sten\b|webley|mills|mosin|nagant|ppsh|rdg-?1|russian|f1_grenade|svt)', path))


# sounds: of these weapons, of the other map, of vehicles that neither of them has
SILENT = r'webley|enfield|nagant|ppsh|sten_|sten\d|svt|mills|t34|tank|aagun|flak88|nebelwerfer'
ONLY_IN = {'subpen': 'druckkammern', 'electriccart': 'druckkammern', 'portcullis': 'malta', 'gate_wood': 'malta'}


def silent(level):
    return lambda path: bool(re.search(SILENT, path)) or any(word in path and where not in level for word, where in ONLY_IN.items())


def changed(path, text):
    """The end when the Axis wins shows officers in a film. They are left out (pack.py), the round ends without them"""
    if not path.endswith('mp_druckkammern_tow.scr'):
        return text
    text, count = re.subn(r'(?s)\nAxisWon:.*?\nDo_Axis_Colonel_End:.*?\nend\b', '''
AxisWon:
	level ignoreclock 1
	forcemusic aux4 aux4
	wait 4
	teamwin axis
end''', text)
    if count != 1:
        raise ValueError(f'{path} is another one than in the demo')
    return text


def names_of(level):
    return os.path.join(HERE, level.rsplit('/', 1)[-1] + '.txt')


def read_log(path):
    with open(path, encoding='latin1') as f:
        return f.read()


def write(folder, name, data):
    path = os.path.join(folder, *name.split('/'))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)


def main(data, out, names=NAMES, step=lambda first, last: lambda done, total: None):
    """names: the files, figures and weapons of the map, in the words of the log of mohgame (see shorten())
    step( from, to ): a function to report progress between these two, which may raise to stop"""
    files = pk3.Files(data)
    if f'maps/{SPEARHEAD[0][0]}.bsp' in files:
        return spearhead(files, out, step)
    if f'maps/{LEVEL}.bsp' not in files:
        raise ValueError('maps in this data: ' + ', '.join(n[5:-4] for n in files.names('maps/', '.bsp')))
    log = read_log(names)
    os.makedirs(os.path.join(out, 'main'), exist_ok=True)
    sprites.save_screen(sprites.screen(files, ('main_b', 480), ('main_a', 0), logo='moh_loading'), os.path.join(out, 'title.565'))
    sprites.save_screen(sprites.screen(files, ('levelbriefing/m3l3_2', 384), ('levelbriefing/m3l3_1', 0)), os.path.join(out, 'briefing.565'))
    pool = concurrent.futures.ProcessPoolExecutor(mp_context=multiprocessing.get_context("spawn"))      # fork may hang after wasmtime ran
    try:
        convert.build(files, LEVEL, log, out, pool, step(0, .55))
        step(.55, .65)(0, 1)
        write(out, 'streams.dat', streams.build(files, [LEVEL], pool))
    finally:
        pool.shutdown(cancel_futures=True)
    step(.65, .7)(0, 1)
    write(out, 'sounds.dat', sounds.build(files, LEVEL))
    made = anims.build(files, step(.7, .85))
    write(out, 'main/anims.dat', made)
    print(f'anims.dat: {len(made)} bytes')
    pack.build(files, [LEVEL], log, os.path.join(out, 'main', 'pak0.pk3'), step(.85, 1))


def spearhead(files, out, step):
    """The demo of Spearhead: every map in a folder of its own, the logic of both together"""
    levels, logs = [level for level, _, _ in SPEARHEAD], [read_log(names_of(level)) for level, _, _ in SPEARHEAD]
    os.makedirs(os.path.join(out, 'main'), exist_ok=True)
    title = sprites.screen(files, ('loading_default_2', 384), ('loading_default_1', 0)).resize((480, 360))
    canvas = sprites.Image.new('RGB', (640, 480))
    canvas.paste(title, (80, -40))          # room for the menu below
    sprites.save_screen(canvas, os.path.join(out, 'title.565'))
    lines = [f'map {level.replace("/", "-")} {name}' for level, _, name in SPEARHEAD] + [' '.join(map(str, line)) for line in GAMES]
    write(out, 'games.txt', ('\n'.join(lines) + '\n').encode())
    pool = concurrent.futures.ProcessPoolExecutor(mp_context=multiprocessing.get_context("spawn"))      # fork may hang after wasmtime ran
    try:
        for i, ((level, picture, _), log) in enumerate(zip(SPEARHEAD, logs)):
            folder, at = os.path.join(out, level.replace('/', '-')), .35 * i
            os.makedirs(folder, exist_ok=True)
            sprites.save_screen(sprites.photo(files, picture), os.path.join(folder, 'briefing.565'))
            convert.build(files, level, log, folder, pool, step(at, at + .32), True, looks.read(level))
            step(at + .32, at + .35)(0, 1)
            write(folder, 'sounds.dat', sounds.build(files, level, silent(level)))
        step(.7, .75)(0, 1)
        write(out, 'streams.dat', streams.build(files, levels, pool))
    finally:
        pool.shutdown(cancel_futures=True)
    made = anims.build(files, step(.75, .88))
    write(out, 'main/anims.dat', made)
    print(f'anims.dat: {len(made)} bytes')
    pack.build(files, levels, ''.join(logs), os.path.join(out, 'main', 'pak0.pk3'), step(.88, 1), unused, True, changed)


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
