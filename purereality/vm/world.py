"""A world for the interpreter: actors with a place, time in steps, input and simple walls.

Seen from above everything is a circle, walls are boxes along the axes. (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import math

from blueprint import Class
from machine import Machine
from natives import V, native
from values import Cell, Obj, Struct, copy, f32


def rotator(yaw):
    return Struct("Rotator", {"Pitch": 0.0, "Yaw": f32(yaw), "Roll": 0.0})


NOWHERE = -32767                                # the height where there is no ground


class World:
    def __init__(self, vm: Machine):
        self.vm, self.actors, self.walls, self.player, self.dt = vm, [], [], None, 0.0
        self.axes: dict[str, float] = {}
        self.touching: set = set()
        self.ground = None                      # function of x and y: how high it is there, or NOWHERE and less
        vm.world = self

    def spawn(self, cls: Class, at=(0.0, 0.0, 0.0), yaw=0.0, name=None, begin=True, **values) -> Obj:
        o = self.vm.new(cls, name)
        o.place, o.turn, o.push, o.begun, o.gone, o.radius, o.speed = V(*at), rotator(yaw), [0.0, 0.0], False, False, 40.0, 600.0
        o.vars.update(copy(values))
        self.actors.append(o)
        if begin:
            self.begin(o)
        return o

    def begin(self, o):
        if not o.begun:
            o.begun = True
            self.event(o, "UserConstructionScript")
            self.event(o, "ReceiveBeginPlay")

    def event(self, o, name, *args):
        if not o.gone and o.cls.find(name):
            self.vm.call(o, name, *args)

    def destroy(self, o):
        if not o.gone:
            self.event(o, "ReceiveDestroyed")
            o.gone = True
            self.actors.remove(o)
            self.vm.waiting = [w for w in self.vm.waiting if w[2] is not o]

    # ----------------------------------------------------------------- input
    def _inputs(self, prefix, *args):
        """The editor names these events after the action or axis, with a number behind."""
        for c in self.player.cls.chain() if self.player else ():
            if isinstance(c, Class):
                for name in [n for n in c.functions if n.startswith(prefix)]:
                    self.vm.call(self.player, name, *args)

    def press(self, action: str):
        self._inputs(f"InpActEvt_{action}_", Struct("Key", {"KeyName": action}))

    # ------------------------------------------------------------------ time
    def step(self, dt: float):
        self.dt = dt = f32(dt)
        for axis, value in self.axes.items():
            self._inputs(f"InpAxisEvt_{axis}_", f32(value))
        for o in list(self.actors):
            self.event(o, "ReceiveTick", self.dt)
        for o in list(self.actors):
            x, y = o.push
            o.push = [0.0, 0.0]
            long = math.hypot(x, y)
            if long > 1e-4:
                k = o.speed * dt / max(1.0, long)
                self.move(o, x * k, y * k)
                o.turn = rotator(math.degrees(math.atan2(y, x)))
        for o in list(self.actors) if self.ground else ():
            self.stand(o)
        self.vm.advance(dt)
        self._touch()

    def free(self, o, x, y):
        r = o.radius
        if self.ground:
            for a, b in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)):
                g = self.ground(x + a * r, y + b * r)
                if g <= NOWHERE or abs(g - o.place.f["Z"]) > 60:
                    return False
        return not any(x0 - r < x < x1 + r and y0 - r < y < y1 + r for x0, y0, x1, y1 in self.walls)

    def move(self, o, dx, dy):
        """Slides along walls. In parts, so that nobody jumps through one."""
        parts = max(1, math.ceil(math.hypot(dx, dy) / 20))
        p = o.place.f
        for _ in range(parts):
            for axis, d in (("X", dx / parts), ("Y", dy / parts)):
                to = {"X": p["X"], "Y": p["Y"], axis: f32(p[axis] + d)}
                if self.free(o, to["X"], to["Y"]):
                    p[axis] = to[axis]
                    self.stand(o)

    def stand(self, o):
        """on the ground, if there is some near the feet"""
        p = o.place.f
        g = self.ground(p["X"], p["Y"]) if self.ground else NOWHERE
        if g > NOWHERE and abs(g - p["Z"]) <= 100:
            p["Z"] = float(g)

    def _touch(self):
        now = {(id(a), id(b)): (a, b) for a in self.actors for b in self.actors if a is not b and distance(a, b) < a.radius + b.radius}
        for key, (a, b) in now.items():
            if key not in self.touching:
                self.event(a, "ReceiveActorBeginOverlap", b)
        here = {id(a): a for a in self.actors}
        for a, b in self.touching - set(now):
            if a in here and b in here:
                self.event(here[a], "ReceiveActorEndOverlap", here[b])
        self.touching = set(now)


def distance(a, b):
    return math.dist(list(a.place.f.values()), list(b.place.f.values()))


# --------------------------------------------------- what Blueprints call
@native
def K2_GetActorLocation(vm, me):
    return copy(me.place)


@native
def K2_GetActorRotation(vm, me):
    return copy(me.turn)


@native
def K2_SetActorLocation(vm, me, to, sweep, hit, teleport):
    v = to.get()
    if sweep.get():
        before = copy(me.place)
        vm.world.move(me, v.f["X"] - before.f["X"], v.f["Y"] - before.f["Y"])
        me.place.f["Z"] = v.f["Z"]
        return me.place != before
    me.place = copy(v)
    return True


@native
def K2_SetActorRotation(vm, me, to, teleport):
    me.turn = copy(to.get())
    return True


@native
def K2_AddActorWorldOffset(vm, me, by, sweep, hit, teleport):
    K2_SetActorLocation(vm, me, Cell([V(*[a + b for a, b in zip(me.place.f.values(), by.get().f.values())])], 0), sweep, hit, teleport)


@native
def GetActorForwardVector(vm, me):
    a = math.radians(me.turn.f["Yaw"])
    return V(math.cos(a), math.sin(a), 0)


@native
def GetDistanceTo(vm, me, other):
    return f32(distance(me, other.get())) if other.get() is not None else 0.0


@native
def FindLookAtRotation(vm, me, a, b):
    x, y, z = [q - p for p, q in zip(a.get().f.values(), b.get().f.values())]
    return Struct("Rotator", {"Pitch": f32(math.degrees(math.atan2(z, math.hypot(x, y)))), "Yaw": f32(math.degrees(math.atan2(y, x))), "Roll": 0.0})


@native
def GetWorldDeltaSeconds(vm, me, *_):
    return vm.world.dt


@native
def GetPlayerPawn(vm, me, world, number):
    return vm.world.player if number.get() == 0 else None


@native
def GetInputAxisValue(vm, me, name):
    return f32(vm.world.axes.get(name.get(), 0.0))


@native
def AddMovementInput(vm, me, direction, scale=Cell([1.0], 0), force=None):
    v, k = direction.get().f, scale.get()
    me.push[0] += v["X"] * k
    me.push[1] += v["Y"] * k


@native
def GetAllActorsOfClass(vm, me, world, cls, out):
    c = cls.get().vars.get("#class") if cls.get() else None
    out.set([o for o in vm.world.actors if c is not None and o.cls.is_a(c.name if isinstance(c, Class) else c)])


@native
def BeginDeferredActorSpawnFromClass(vm, me, world, cls, transform, *_):
    c, t = cls.get().vars.get("#class"), transform.get()
    return vm.world.spawn(c, t.f["Translation"].f.values(), begin=False) if isinstance(c, Class) else None


@native
def FinishSpawningActor(vm, me, o, transform):
    vm.world.begin(o.get())
    return o.get()


@native
def K2_DestroyActor(vm, me):
    vm.world.destroy(me)


__all__ = ["World", "distance"]
