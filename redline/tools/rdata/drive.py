"""How a car drives: engine, gears, brakes, tyres and steering as src/game.c calculates with them.

from_carp reads the description that lies with the cars of the third and fourth game; made() invents one.
What the numbers of carp.txt mean was found out by calculating: the revs for each speed there follow from gear, final
drive and tyre (but not in the highest gears), and torque and gears give the table of accelerations in the same file. Nothing is from the program.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import math
import struct
from dataclasses import dataclass, field

import numpy as np

G, TICK, POINTS = 9.81, 32, 32          # TICK: steps of the game each second, in which the file counts
SIZE = 4 * (3 * 8 + POINTS + 19 + 2)


@dataclass
class Drive:
    revs: list                          # [reverse, first gear, ...]: share of the highest revs for each m/s
    pull: list                          # the same: m/s2 with the full torque
    torque: np.ndarray                  # share of the full torque from 0 to the highest revs
    top: float
    idle: float = .15
    shift: float = .16                  # s without pull
    brake: float = 11.5                 # m/s2
    front_brake: float = .6
    front_drive: float = 0.0            # 0: rear wheels, 1: front wheels
    front_grip: float = .5
    transfer: float = .4                # how much of the weight goes to the other axle
    down: float = .0013                 # the air presses the car down, with the square of the speed
    coast: float = .3                   # the engine brakes without gas
    circle: float = 5.0                 # m, the smallest one
    pedals: tuple = (6.0, 10.0, 12.0, 10.0, 4.5, 8.0)      # each second: gas on, off, brake on, off, steering in, out
    abs: bool = True
    grip: float = 1.0
    up: list = field(default_factory=list)
    accel: float = 0.0
    drag: float = 0.0

    def force(self, gear, v):
        r = np.maximum(np.asarray(v, float) * self.revs[gear], self.idle)
        return np.interp(r, np.linspace(0, 1, POINTS), self.torque) * self.pull[gear] * (r <= 1.0001)

    def finish(self):
        """when to change up, the best acceleration, and the air that ends it at the top speed"""
        n = len(self.revs)
        v = np.linspace(0, self.top, 400)
        all_ = np.array([self.force(g, v) for g in range(1, n)])
        self.drag = max(float(all_[:, -1].max()), .15) / self.top ** 2
        self.accel = float((all_.max(0) - self.drag * v * v).max())
        self.up = [0.0]
        for g in range(1, n):
            end = 1 / self.revs[g]
            if g == n - 1:
                self.up.append(1e3)
                continue
            x = np.linspace(end * .45, end * .985, 80)
            better = self.force(g + 1, x) > self.force(g, x)
            self.up.append(float(x[np.argmax(better)] if better.any() else x[-1]))
        for g in range(2, n):                   # never back and forth
            self.up[g] = max(self.up[g], self.up[g - 1] * 1.05)
        return self

    def pack(self) -> bytes:
        eight = lambda x: struct.pack("<8f", *(list(x) + [0] * 8)[:8])
        return (eight(self.up) + eight(self.revs) + eight(self.pull) + np.asarray(self.torque, "<f4").tobytes()
                + struct.pack("<19f2I", self.top, self.accel, self.drag, self.idle, self.shift, self.brake, self.front_brake, self.front_drive, self.front_grip,
                              self.transfer, self.down, self.coast, self.circle, *self.pedals, len(self.revs) - 1, int(self.abs)))


def from_carp(c: dict) -> Drive | None:
    """None if something is missing or cannot be"""
    def one(k, low, high, other=None):
        x = c.get(k) or [other]
        if x[0] is None or not math.isfinite(x[0]) or not low <= x[0] <= high:
            if other is None:
                raise ValueError(k)
            return other
        return x[0]
    try:
        mass, red, idle, top = one(2, 400, 20000), one(13, 1500, 20000), one(12, 100, 5000), one(14, 15, 150)
        final, ratio, gain, curve = one(11, .5, 20), c[8], c[9], np.array(c[10], float)
        tyre = c.get(36) or [225, 50, 16]
        radius = tyre[2] * .0127 + tyre[0] * tyre[1] / 1e5
        if not .15 < radius < .8 or len(curve) < 8 or not np.isfinite(curve).all() or not 20 < curve.max() < 5000:
            return None
        revs, pull = [], []
        for i in [0] + list(range(2, min(len(ratio), len(gain), 8))):
            if not (.1 < ratio[i] < 20 and .1 < gain[i] < 3):
                break
            table = abs(c[7][i]) if len(c.get(7, ())) > i else 0            # counts, it differs from the gears at the top
            revs.append((table if 5 < table < 2000 else ratio[i] * final / radius * 30 / math.pi) / red)
            pull.append(curve.max() * ratio[i] * final * gain[i] / radius / mass)
        if len(revs) < 3 or any(a <= b for a, b in zip(revs[1:], revs[2:])) or 1 / revs[-1] < top * .8:
            return None
        torque = np.interp(np.linspace(0, red, POINTS), np.arange(len(curve)) * 256, curve.clip(0) / curve.max())
        rate = lambda k, other: min(max(one(k, .5, 128, other) / 128 * TICK, 1.5), 32)
        return Drive(revs, pull, torque, top, idle / red, one(4, 0, 40, 6) / TICK, one(18, 3, 25, 10), one(19, .1, .95, .55), one(16, 0, 1, 0), one(25, .3, .7, .5),
                     one(33, 0, 1, .4), one(31, 0, .01, .0013), one(32, 0, 1, .3), one(34, 3, 15, 6),
                     (rate(20, 16), rate(21, 32), rate(22, 64), rate(23, 32), rate(28, 16), rate(29, 32)), bool(one(17, 0, 1, 1)),
                     min(max(one(30, .5, 8, 3.1) / 3.1, .6), 1.5)).finish()             # 3.1: the tyres of our own middle class
    except (KeyError, IndexError, ValueError, TypeError):
        return None


def made(top, accel, grip=1.0, gears=6, peak=.68, wide=.75, **more) -> Drive:
    """peak: share of the revs with the best torque; wide: how much of it is there everywhere"""
    x = np.linspace(0, 1, POINTS)
    torque = wide + (1 - wide) * np.cos((x - peak) * math.pi / 1.3)
    torque *= np.where(x > .9, 1 - (x - .9) * 1.5, 1)
    ends = np.geomspace(.24 * top, 1.04 * top, gears)
    revs = [1 / ends[0] * 1.1] + [1 / e for e in ends]
    d = Drive(revs, [r / revs[1] for r in revs], torque / torque.max(), top, grip=grip, **more).finish()
    k = accel / d.accel                 # drag and pull belong together
    d.pull = [p * k for p in d.pull]
    return d.finish()
