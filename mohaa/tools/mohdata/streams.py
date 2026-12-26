"""Voices, music and the sound of the surroundings: too long for the memory of
the sound chip, the game reads them from the disc while they play.

Writes streams.dat, see mohaa/docs/FORMAT.md. Needs miniaudio for the music."""
import re
import struct

import numpy as np

from . import pk3, sounds
from .figures import name_hash

VOICE, MUSIC = 16000, 22050       # samples per second
BLOCK = 14 * 1024                 # bytes of one side of the music that are read at once: 28672 samples
SECTOR = 2048
STEREO, IS_MUSIC = 1 << 31, 1 << 30
SILENCE = b'\x80'                 # two steps that cancel each other out
MENU = 'sound/music/mus_maintheme.mp3'
STEPS = [230, 230, 230, 230, 307, 409, 512, 614]


def encode(sound):
    """Yamaha ADPCM like sounds.adpcm(), but one long sound. At the end the
    decoder is back at the start, so the music can go round."""
    value, step, codes = 0, 127, bytearray(len(sound))
    for t, wanted in enumerate(sound):
        change = wanted - value
        size = (change if change >= 0 else -change) * 4 // step
        most = (262136 // step - 1) >> 1
        if size > most:
            size = most
        if size > 7:
            size = 7
        moved = step * (2 * size + 1) >> 3
        if change < 0:
            value -= moved
            codes[t] = size | 8
            if value < -32768:
                value = -32768
        else:
            value += moved
            codes[t] = size
            if value > 32767:
                value = 32767
        step = step * STEPS[size] >> 8
        step = 127 if step < 127 else 24576 if step > 24576 else step
    codes = np.frombuffer(bytes(codes), np.uint8)
    return (codes[0::2] | codes[1::2] << 4).tobytes()


def decoded(data, channels):
    """a piece of music as whole blocks, with silent ends"""
    try:
        import miniaudio
    except ImportError:
        raise ValueError('The music needs the Python package miniaudio')
    made = miniaudio.decode(data, miniaudio.SampleFormat.SIGNED16, channels, MUSIC)
    sound = np.frombuffer(made.samples, np.int16).reshape(-1, channels).astype(np.float64)
    count = max(1, len(sound) // (BLOCK * 2)) * BLOCK * 2
    sound = np.pad(sound[:count], ((0, max(0, count - len(sound))), (0, 0)))
    sound[-256:] = 0
    fade = np.linspace(0, 1, 4096)[:, None]
    sound[:4096] *= fade
    sound[-256 - 4096:-256] *= fade[::-1]
    return [np.rint(sound[:, c]).astype(int).tolist() for c in range(channels)]


def moods(files, level):
    """(name for the game, file, volume) of music/LEVEL.mus: what is heard around the player"""
    name = f'music/{level}.mus'
    if name not in files:
        return []
    folder, tracks, volume = '', {}, {}
    for line in files.text(name).splitlines():
        words = re.sub(r'//.*', '', line).split()
        if len(words) < 2:
            continue
        if words[0] == 'path':
            folder = words[1]
        elif words[0][0] == '!':
            if words[1] == 'volume':
                volume[words[0][1:]] = float(words[2])
        else:
            tracks[words[0]] = pk3.clean(f'{folder}/{words[1]}')
    return [(f'{name}/{mood}', path, volume.get(mood, 1)) for mood, path in tracks.items()]


def build(files, levels, pool):
    """the content of streams.dat for these maps; b'' when the data has neither voices nor music"""
    levels = [level.lower() for level in levels]
    names = [n for n in sorted({n for level in levels for n in sounds.wanted(files, level)}) if files.beside(n) and n.endswith('.wav')]
    voices = [sounds.samples(files.read(n)) for n in names]
    voices = [sounds.resampled(s, r, VOICE) for s, r in voices]
    pieces = [(n, len(p) * 2, 200, p) for n, p in zip(names, sounds.adpcm(voices))] if names else []
    script = '\n'.join(files.text(f'maps/{level}.scr') for level in levels if f'maps/{level}.scr' in files)
    around = [mood for level in levels for mood in moods(files, level.rsplit('/', 1)[-1])]
    music = [(pk3.clean(n), pk3.clean(n), 1) for n in sorted(set(re.findall(r'sound/music/\S+?\.mp3', script, re.I)) | {MENU})]
    wanted = {path: channels for some, channels in ((around, 1), (music, 2)) for _, path, _ in some if path in files}
    coded = {path: [pool.submit(encode, c) for c in decoded(files.read(path), channels)] for path, channels in wanted.items()}
    body, table, placed = bytearray(), [], {}

    def put(data):
        at = len(body) // SECTOR
        body.extend(data + SILENCE * (-len(data) % SECTOR))
        return at
    for path, sides in coded.items():
        sides = [s.result() for s in sides]
        placed[path] = put(b''.join(s[at:at + BLOCK] for at in range(0, len(sides[0]), BLOCK) for s in sides)), len(sides[0]) * 2
    for name, path, volume in around + music:
        if path in placed:
            at, count = placed[path]
            table.append([name_hash(name), at, count | IS_MUSIC | (STEREO if wanted[path] == 2 else 0), round(volume * 200)])
    for name, count, volume, data in pieces:
        table.append([name_hash(name), put(data), count, volume])
    if not table:
        return b''
    first = (16 + 12 * len(table) + SECTOR - 1) // SECTOR
    head = struct.pack('<4s3I', b'MOHV', len(table), VOICE | MUSIC << 16, BLOCK)
    head += b''.join(struct.pack('<3I', h, first + at | volume << 24, count) for h, at, count, volume in sorted(table))
    print(f'streams.dat: {len(pieces)} voices, {sum(map(len, voices)) / VOICE:.0f} seconds, {len(placed)} pieces of music, '
          f'{first * SECTOR + len(body)} bytes')
    return head.ljust(first * SECTOR, b'\0') + bytes(body)
