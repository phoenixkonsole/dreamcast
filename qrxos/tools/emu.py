#!/usr/bin/env python3
"""Drives QRX OS One in Flycast on a virtual display, for the tests.

  emu.py DISC.gdi OUTDIR STEP...
Steps: wait:SEC  until:REGEX[:SEC]  shot:NAME  move:X,Y  click:X,Y  dclick:X,Y  rclick:X,Y  down  up
       type:TEXT  key:NAME (xdotool)  hold:KEY,SEC  log:TEXT
Screen coordinates are the Dreamcast's 640 x 480. Needs Xvfb, xdotool, ImageMagick and
FLYCAST (default: ../scripts/flycast-flatpak.sh). The console goes to OUTDIR/console.log.
Environment: EMU_DEVICES=kbd,mouse,pad (ports A..), EMU_CFG=more Flycast options, EMU_DISPLAY.
"""
import os
import re
import subprocess
import sys
import tempfile
import time

here = os.path.dirname(os.path.abspath(__file__))
disc, out, steps = sys.argv[1], sys.argv[2], sys.argv[3:]
os.makedirs(out, exist_ok=True)
disp = os.environ.get('EMU_DISPLAY', ':%d' % (90 + os.getpid() % 900))
flycast = os.environ.get('FLYCAST', os.path.join(here, '../../scripts/flycast-flatpak.sh'))
log = os.path.join(out, 'console.log')
tmp = tempfile.TemporaryDirectory()
env = dict(os.environ, DISPLAY=disp, LIBGL_ALWAYS_SOFTWARE='1', XDG_CONFIG_HOME=tmp.name + '/c',
           XDG_DATA_HOME=tmp.name + '/d', XDG_RUNTIME_DIR=tmp.name)
env.setdefault('SDL_AUDIODRIVER', 'dummy')
env.pop('WAYLAND_DISPLAY', None)
os.makedirs(tmp.name + '/c'), os.makedirs(tmp.name + '/d')
ids = {'pad': 0, 'kbd': 5, 'mouse': 6, 'none': 10}
devs = os.environ.get('EMU_DEVICES', 'kbd,mouse').split(',')
cfg = ['config:Debug.SerialConsoleEnabled=yes', 'config:UseReios=yes', 'config:FastGDRomLoad=yes', 'window:width=640', 'window:height=480',
       'config:rend.RenderToTextureBuffer=yes', 'config:rend.Resolution=480', 'config:rend.ShowFPS=no', 'config:rend.vsync=no',
       'config:Dreamcast.Region=1', 'config:Dreamcast.Broadcast=0', 'config:Dreamcast.Cable=0']
for i, d in enumerate(devs):
    cfg.append(f'input:device{i + 1}={ids[d]}')
    if d == 'pad':
        cfg += [f'input:device{i + 1}.1=1', f'input:device{i + 1}.2=10']
    if d == 'mouse':
        cfg.append(f'input:maple_sdl_mouse={i}')
    if d == 'kbd':
        cfg.append(f'input:maple_sdl_keyboard={i}')
if os.environ.get('EMU_CFG'):
    cfg += os.environ['EMU_CFG'].split(',')
xv = subprocess.Popen(['Xvfb', disp, '-screen', '0', '640x480x24', '-nolisten', 'tcp'], stderr=subprocess.DEVNULL)
time.sleep(0.7)
fc = subprocess.Popen([flycast, '-config', ','.join(cfg), os.path.realpath(disc)], env=env, stdout=open(log, 'wb'), stderr=subprocess.STDOUT)


def text():
    return open(log, 'rb').read().decode('latin1')


def xdo(*a):
    subprocess.run(['xdotool', *map(str, a)], env=env, check=False, stderr=subprocess.DEVNULL)


def shot(name):
    subprocess.run(['import', '-window', 'root', os.path.join(out, name + '.png')], env=env, check=True)


def pointer():
    m = re.findall(r'pointer (-?\d+) (-?\d+)', text())
    return tuple(map(int, m[-1])) if m else (320, 240)


def move(x, y):
    """The Dreamcast's mouse is relative: steered by what the kernel reports (Startup: debug)"""
    for _ in range(60):
        px, py = pointer()
        if abs(px - x) <= 1 and abs(py - y) <= 1:
            time.sleep(0.12)
            if pointer() == (px, py):
                return
            continue
        dx, dy = x - px, y - py
        k = 0.3 if max(abs(dx), abs(dy)) > 12 else 0.6
        step = lambda d: int(d * k) or (1 if d > 0 else -1 if d < 0 else 0)
        xdo('mousemove_relative', '--', step(dx), step(dy))
        time.sleep(0.13)
    print('pointer stuck at', pointer(), 'wanted', x, y)


ok = True
try:
    for s in steps:
        op, _, arg = s.partition(':')
        if fc.poll() is not None:
            print('Flycast ended'); ok = False; break
        if op == 'wait':
            time.sleep(float(arg))
        elif op == 'until':
            m = re.match(r'(.*):(\d+)$', arg)
            pat, sec = (m.group(1), int(m.group(2))) if m else (arg, 40)
            end = time.time() + sec
            while time.time() < end and not re.search(pat, text()) and fc.poll() is None:
                time.sleep(0.2)
            hit = re.search(pat, text())
            print('until', pat, 'ok' if hit else 'MISSED'); ok &= bool(hit)
        elif op == 'shot':
            shot(arg)
        elif op == 'move':
            move(*map(int, arg.split(',')))
        elif op in ('click', 'dclick', 'rclick'):
            if arg:
                move(*map(int, arg.split(',')))
            time.sleep(0.15)
            b = 3 if op == 'rclick' else 1
            for _ in range(2 if op == 'dclick' else 1):
                xdo('mousedown', b); time.sleep(0.08); xdo('mouseup', b); time.sleep(0.08)
        elif op == 'down':
            xdo('mousedown', 1)
        elif op == 'up':
            xdo('mouseup', 1)
        elif op == 'type':
            for ch in arg:
                n = {' ': 'space', '-': 'minus', '.': 'period', '/': 'slash', ',': 'comma', ':': 'colon', '"': 'quotedbl', '>': 'greater',
                     '#': 'numbersign', '?': 'question', '=': 'equal', '_': 'underscore', '*': 'asterisk', '+': 'plus', '|': 'bar', ';': 'semicolon', '$': 'dollar', '&': 'ampersand', "'": 'apostrophe', '(': 'parenleft', ')': 'parenright'}.get(ch, ch)
                shift = ch.isupper() or ch in ':"?_*+()>#|$&'
                if shift:
                    xdo('keydown', 'Shift_L'); time.sleep(0.03)
                xdo('keydown', n); time.sleep(0.04); xdo('keyup', n); time.sleep(0.03)
                if shift:
                    xdo('keyup', 'Shift_L'); time.sleep(0.03)
        elif op == 'key':
            xdo('keydown', arg); time.sleep(0.08); xdo('keyup', arg); time.sleep(0.08)
        elif op == 'hold':          # hold:KEY,SEC
            k, sec = arg.split(',')
            xdo('keydown', k); time.sleep(float(sec)); xdo('keyup', k); time.sleep(0.1)
        else:
            sys.exit('unknown step ' + s)
finally:
    fc.kill() if fc.poll() is None else None
    fc.wait()
    xv.terminate(); xv.wait()
sys.exit(0 if ok else 1)
