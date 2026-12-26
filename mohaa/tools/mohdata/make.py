#!/usr/bin/env python3
"""Medal of Honor: Allied Assault -> Dreamcast.

    PYTHONPATH=mohaa/tools python3 -m mohdata.make DATA OUT

DATA is the folder with YOUR .pk3 archives of the demo. The output contains
data of the game: keep it to yourself, it is not in this repository.

Needs Python 3 with numpy, Pillow and miniaudio. Format of the files: mohaa/docs/FORMAT.md
"""
import concurrent.futures
import os
import sys

# one process per core: no further threads inside of them
os.environ.setdefault('OPENBLAS_NUM_THREADS', '1')

from . import anims, convert, pack, pk3, sounds, streams

LEVEL = 'm3l3'
FILES = ('title.565', 'briefing.565', 'map.dat', 'map.tex', 'sounds.dat', 'streams.dat', 'main/pak0.pk3', 'main/anims.dat')
NAMES = os.path.join(os.path.dirname(os.path.abspath(__file__)), LEVEL + '.txt')


def main(data, out, names=NAMES, step=lambda first, last: lambda done, total: None):
    """names: the files, figures and weapons of the map, in the words of the log of mohgame (see shorten())
    step( from, to ): a function to report progress between these two, which may raise to stop"""
    files = pk3.Files(data)
    if f'maps/{LEVEL}.bsp' not in files:
        raise ValueError('maps in this data: ' + ', '.join(n[5:-4] for n in files.names('maps/', '.bsp')))
    with open(names, encoding='latin1') as f:
        log = f.read()
    os.makedirs(os.path.join(out, 'main'), exist_ok=True)
    pool = concurrent.futures.ProcessPoolExecutor()
    try:
        convert.build(files, LEVEL, log, out, pool, step(0, .55))
        step(.55, .65)(0, 1)
        with open(os.path.join(out, 'streams.dat'), 'wb') as f:
            f.write(streams.build(files, LEVEL, pool))
    finally:
        pool.shutdown(cancel_futures=True)
    step(.65, .7)(0, 1)
    made = sounds.build(files, LEVEL)
    with open(os.path.join(out, 'sounds.dat'), 'wb') as f:
        f.write(made)
    made = anims.build(files, step(.7, .85))
    with open(os.path.join(out, 'main', 'anims.dat'), 'wb') as f:
        f.write(made)
    print(f'anims.dat: {len(made)} bytes')
    pack.build(files, LEVEL, log, os.path.join(out, 'main', 'pak0.pk3'), step(.85, 1))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
