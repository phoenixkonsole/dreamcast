#!/usr/bin/env python3
"""steady.py FILM-FOLDER OUT.mkv: a film of tour.sh (VIDEO=1 SOUND=1) in the time of the game.

A computer that is busy shows the pictures of the emulator too early or too late.
While filming, the game writes the time of every picture (in 1/59.94 s) into the lowest
eight lines. This puts the pictures back to their time, 30 a second, cuts the
lines off, and adds the sound. Needs ffmpeg and numpy."""
import os
import subprocess
import sys

import numpy as np

W, H, CUT = 640, 480, 472
SCREEN = 0.016683


def grabs(path):
    p = subprocess.Popen(['ffmpeg', '-loglevel', 'error', '-i', path, '-vsync', '0', '-f', 'rawvideo', '-pix_fmt', 'yuv420p', '-'], stdout=subprocess.PIPE)
    size = W * H * 3 // 2
    while len(data := p.stdout.read(size)) == size:
        yield data
    p.wait()


def number(data):
    """The time in the picture, None: there is none"""
    line = np.frombuffer(data, 'u1', W, 476 * W).reshape(40, 16)[:, 4:12].mean(1)
    if ((line > 60) & (line < 190)).any() or line[0] < 128 or line[1] > 128 or (line[22:] > 128).any():
        return None
    return sum(1 << i for i in range(20) if line[2 + i] > 128)


def main():
    folder, out = sys.argv[1:]
    pictures, last = {}, None
    for data in grabs(os.path.join(folder, 'video.mkv')):
        n = number(data)
        if n is not None and n != last:
            pictures[n] = data
            last = n
    times = sorted(pictures)
    gaps = np.diff(times)
    length = (times[-1] - times[0]) * SCREEN
    print(f'{len(times)} pictures in {length:.2f} s; after 1/30 s: {(gaps == 2).sum()}, later: {(gaps > 2).sum()}, longest {gaps.max() / 60:.2f} s')
    # the sound ends with the film
    sound = os.path.join(folder, 'sound.raw')
    skip = max(0, os.path.getsize(sound) / 176400 - length)
    p = subprocess.Popen(['ffmpeg', '-loglevel', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'yuv420p', '-video_size', f'{W}x{H}', '-framerate', '30000/1001', '-i', '-',
                          '-ss', f'{skip:.3f}', '-f', 's16le', '-ar', '44100', '-ac', '2', '-i', sound, '-vf', f'crop={W}:{CUT}:0:0', '-shortest',
                          '-c:v', 'libx264', '-preset', 'fast', '-crf', '12', '-g', '15', '-c:a', 'pcm_s16le', out], stdin=subprocess.PIPE)
    at = 0
    for t in range(times[0], times[-1] + 1, 2):
        while at + 1 < len(times) and times[at + 1] <= t:
            at += 1
        p.stdin.write(pictures[times[at]])
    p.stdin.close()
    sys.exit(p.wait())


if __name__ == '__main__':
    main()
