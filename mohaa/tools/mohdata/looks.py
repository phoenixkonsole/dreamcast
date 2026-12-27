"""How large the textures of a map for several players ought to be: MAP.looks from what sys/moh_look.cpp measured.

    python3 -m mohdata.looks DATA LEVEL LOG        DATA: folder with the .pk3 of the demo

A line for every material that can be seen: its name, and of 100000 looks how many needed 8, 16, ... 2048 points for one
point on the screen. Textures.fit() in convert.py shares out the video memory with it."""
import os
import re
import sys

from . import convert, pk3

HERE = os.path.dirname(os.path.abspath(__file__))


def path_of(level):
    return os.path.join(HERE, level.rsplit('/', 1)[-1] + '.looks')


def read(level):
    if not os.path.exists(path_of(level)):
        return None
    with open(path_of(level)) as f:
        return {line.split()[0]: [float(v) for v in line.split()[1:]] for line in f if line.strip()}


class Done(Exception):
    pass


def names(data, level):
    """The number of every material, as convert.build() gives them"""
    from . import make          # which needs this file too
    found = {}

    def finish(textures, progress):
        found.update(textures.index)
        raise Done
    finish, convert.Textures.finish = convert.Textures.finish, finish
    try:
        convert.build(pk3.Files(data), level, make.read_log(make.names_of(level)), None, None, party=True)
    except Done:
        return {number: name for name, number in found.items()}
    finally:
        convert.Textures.finish = finish


def main(data, level, log):
    name = names(data, level)
    with open(log, errors='replace') as f:
        rows = re.findall(r'^\[look\] (\d+)((?: \d\.\d+){9})$', f.read(), re.M)
    with open(path_of(level), 'w') as f:
        for number, shares in rows:
            f.write(' '.join([name[int(number)], *(f'{float(v) * 1e5:.3g}' for v in shares.split())]) + '\n')
    print(f'{path_of(level)}: {len(rows)} materials')


if __name__ == '__main__':
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
