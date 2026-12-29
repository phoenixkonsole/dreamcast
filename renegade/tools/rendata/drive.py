"""How the vehicles of the original drive. Its engine moves a body by the forces of each wheel (wwphys: rbody.cpp, wheel.cpp,
trackedvehicle.cpp, motorvehicle.cpp, wheelvehicle.cpp). Here the same forces act on level ground, and what comes out is measured:
the four numbers our simpler vehicles need."""
import math
import struct

GRAVITY = 9.8
STEP = 1 / 120
BODY, DRAG, SPRINGS, TRACKS, MOTOR, STEERING = 0x4486001, 0x1106651, 0x1823D530, 0x418032D, 0x516001, 0x990067


def turning(files, path):
    """The curve of an engine: (radians a second, part of the greatest torque)"""
    def keys(raw):
        at = 0
        while at + 8 <= len(raw):
            kind, size = struct.unpack_from("<2I", raw, at)
            body = raw[at + 8:at + 8 + (size & 0x7FFFFFFF)]
            if kind == 0x20656:
                return body
            if kind != 0x20655 and len(body) >= 8:
                found = keys(body)
                if found:
                    return found
            at += 8 + (size & 0x7FFFFFFF)
        return None

    raw = keys(files.read(path.split("\\")[-1].lower()))
    rows = [struct.unpack_from("<2f", raw, i) for i in range(0, len(raw) - 11, 12)]
    return sorted((t, p) for p, t in rows)


def between(curve, x):
    if x <= curve[0][0]:
        return curve[0][1]
    for (a, p), (b, q) in zip(curve, curve[1:]):
        if x <= b:
            return p + (q - p) * (x - a) / (b - a)
    return curve[-1][1]


class Machine:
    def __init__(self, files, definition, tree, box):
        leaf = {x.kind: x for x in definition.leaves()}
        self.mass = leaf[BODY].get(0, "f")
        self.weight = self.mass * leaf[BODY].get(1, "f") * GRAVITY * leaf[SPRINGS].get(3, "f")
        self.drag = leaf[DRAG].get(0, "f")
        size = [2 * e + abs(c) for c, e in zip(box.center, box.extent)]
        self.inertia = self.mass * (size[0] ** 2 + size[1] ** 2) / 12
        self.wheels = []                    # x, y, radius, letters
        for p in tree.pivots:
            name = p[0].upper()
            if name.startswith("WHEELP") and "F" not in name[8:]:
                c = next(q for q in tree.pivots if q[0].upper() == "WHEELC" + name[6:])
                self.wheels.append((p[2][0], p[2][1], math.dist(c[2], (0, 0, 0)), name[8:]))
        self.tracks = leaf.get(TRACKS)
        if self.tracks:
            self.torque, self.scale = self.tracks.get(0, "f"), self.tracks.get(3, "f")
        else:
            m = leaf[MOTOR]
            self.torque, self.curve = m.get(0, "f"), turning(files, m.get(1, "s"))
            self.gears = [m.get(3 + i, "f") * m.get(9, "f") for i in range(m.get(2, "i"))]
            self.up, self.down = (m.get(i, "f") * math.pi / 30 for i in (13, 14))
            self.steer = leaf[STEERING].get(0, "f")

    def run(self, forward, left, seconds):
        """Speed forwards and turning after every step"""
        vx = vy = turn = 0.0
        gear, shifting, out = 0, 0.0, []
        load = self.weight / len(self.wheels)
        driven = [w for w in self.wheels if "E" in w[3]]
        for _ in range(int(seconds / STEP)):
            if not self.tracks:
                engine = sum((vx - turn * w[1]) / w[2] for w in driven) / len(driven) * self.gears[gear]
                shifting -= STEP
                if shifting <= 0:
                    if engine > self.up and gear < len(self.gears) - 1:
                        gear, shifting = gear + 1, 1
                    elif engine < self.down and gear:
                        gear, shifting = gear - 1, 1
                axle = self.torque * forward * between(self.curve, abs(engine)) * self.gears[gear] / len(driven)
            fx = fy = spin = 0.0
            for x, y, radius, letters in self.wheels:
                a = self.steer * left if "S" in letters else -self.steer * left if "I" in letters else 0
                c, s = math.cos(a), math.sin(a)
                px, py = vx - turn * y, vy + turn * x
                along, across = px * c + py * s, py * c - px * s
                if self.tracks:
                    side = -1 if "L" in letters else 1
                    push = (forward + side * left) * self.torque * (1 - abs(left) * (1 - self.scale)) / radius - load * along / 5
                    slip, most = -load * across / 5, .9 * load
                else:
                    push = -math.copysign(min(load * abs(along) / 7.5, load * .001), along) + (axle / radius if "E" in letters else 0)
                    slip, most = -math.copysign(min(load * abs(across) / 7.5, load), across), load
                force = math.hypot(push, slip)
                if force > most:
                    push, slip = push * most / force, slip * most / force
                wx, wy = push * c - slip * s, push * s + slip * c
                fx, fy, spin = fx + wx, fy + wy, spin + x * wy - y * wx
            speed = math.hypot(vx, vy)
            fx, fy = fx - self.drag * speed * vx, fy - self.drag * speed * vy
            vx, vy = vx + (fx / self.mass + vy * turn) * STEP, vy + (fy / self.mass - vx * turn) * STEP
            turn += spin / self.inertia * STEP
            out.append((vx, turn))
        return out

    def figures(self):
        """Metres a second, seconds until then, radians a second, and which part of the speed is left with full steering"""
        way = self.run(1, 0, 25)
        speed = way[-1][0]
        until = next(i for i, (v, _) in enumerate(way) if v >= .9 * speed) * STEP / .9
        slower, turn = self.run(1, 1, 12)[-1]
        return speed, until, abs(turn), slower / speed
