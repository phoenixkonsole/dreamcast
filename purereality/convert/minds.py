"""PureReality: behaviour trees, as dc/minds.h reads them. (c) 2026 Pascal Papara, GPL v3

A tree becomes a list of nodes, the parents first. Decorators and services stand behind the node they belong to."""
import struct

from blueprint import Class
from values import Obj, Struct

P = struct.pack
(SELECTOR, SEQUENCE, PARALLEL, TASK, MOVE, WAIT, SUBTREE, OTHER, SOUND, TURN), (SERVICE, BLACK, COOL, LOOP, CONDITION, FLIP, LIMIT) = range(10), range(20, 27)
NODES = {"BTComposite_Selector": SELECTOR, "BTComposite_Sequence": SEQUENCE, "BTComposite_SimpleParallel": PARALLEL, "BTTask_MoveTo": MOVE, "BTTask_MoveDirectlyToward": MOVE, "BTTask_Wait": WAIT, "BTTask_WaitBlackboardTime": WAIT,
         "BTTask_RunBehavior": SUBTREE, "BTTask_PlaySound": SOUND, "BTTask_RotateToFaceBBEntry": TURN, "BTDecorator_Blackboard": BLACK, "BTDecorator_Cooldown": COOL, "BTDecorator_Loop": LOOP, "BTDecorator_ForceSuccess": FLIP, "BTDecorator_TimeLimit": LIMIT}


class Minds:
    """Part of game.Game"""
    def behaviour(self, o):
        """Number of a behaviour tree; what its nodes are made of joins the game. -1: it is not here"""
        ref = self.home(o)
        if not ref:
            return -1
        if ref not in self.trees:
            self.trees[ref] = len(self.trees)
            l = self.loader.load(ref[0])
            for i in range(1, len(l.package.exports) + 1):
                c = l.object(i).cls
                if isinstance(c, Class) and c.package:
                    self.want(c)
                elif l.kind(i) == "BTTask_RunBehavior":
                    self.behaviour(self.values(ref[0], i).get("BehaviorAsset"))
        return self.trees[ref]

    def minds(self):
        out = [self._tree(*ref) for ref in self.trees]
        return P("<H", len(out)) + b"".join(out)

    def _tree(self, path, name):
        l, rows = self.loader.load(path), []
        top = next(i for i, e in enumerate(l.package.exports, 1) if e.name == name and l.kind(i) == "BehaviorTree")

        def put(o, up, before=()):
            i = self.at(l, o)
            if not i or len(rows) > 500:
                return
            here = len(rows)
            rows.append((i, up))
            v = self.values(path, i)
            for x in before:
                if self.at(l, x):
                    rows.append((self.at(l, x), here))
            for x in v.get("Services") or []:
                if self.at(l, x):
                    rows.append((self.at(l, x), here))
            for c in v.get("Children") or []:
                kid = c.f.get("ChildComposite") or c.f.get("ChildTask")
                if kid is not None:
                    put(kid, here, c.f.get("Decorators") or ())
        v = self.values(path, top)
        put(v.get("RootNode"), -1, v.get("RootDecorators") or ())
        return P("<H", len(rows)) + b"".join(self._mind(l, i, up) for i, up in rows)

    def _mind(self, l, i, up):
        v, c = self.values(l.name, i), l.object(i).cls
        own = isinstance(c, Class) and c.package
        kind = NODES.get(l.kind(i), OTHER)
        if own:
            kind = SERVICE if c.is_a("BTService") else CONDITION if c.is_a("BTDecorator") else TASK
        elif kind == OTHER:
            if l.kind(i).startswith("BTDecorator"):
                kind = FLIP
            elif l.kind(i).startswith("BTService"):
                kind = SERVICE
            self.note(f"behaviour {l.name.rsplit('/', 1)[-1]}: {l.kind(i)} is not known here")
        key = v.get("BlackboardKey")
        key = str(key.f.get("SelectedKeyName", "None")) if isinstance(key, Struct) else "None"
        first, second = {MOVE: (v.get("AcceptableRadius", 50.0), 0), WAIT: (v.get("WaitTime", 5.0), v.get("RandomDeviation", 0.0)), COOL: (v.get("CoolDownTime", 5.0), 0), LIMIT: (v.get("TimeLimit", 5.0), 0),
                         LOOP: (-1 if v.get("bInfiniteLoop") else v.get("NumLoops", 3), 0), SERVICE: (v.get("Interval", .5), v.get("RandomDeviation", .1)), TURN: (v.get("Precision", 10.0), 0)}.get(kind, (0, 0))
        extra = -1
        if kind == BLACK:
            first, second = float(v.get("FloatValue") or v.get("IntValue") or 0), 0
        elif kind == SUBTREE:
            extra = self.behaviour(v.get("BehaviorAsset"))
        elif kind == SOUND:
            o = v.get("SoundToPlay")
            extra = self.wave(o) if isinstance(o, Obj) else -1
        stop = {"Self": 1, "LowerPriority": 2, "Both": 3}.get(str(v.get("FlowAbortMode", "None")).rsplit(":", 1)[-1], 0)
        number = v.get("OperationType", 0)
        out = P("<BhhHBBBff", kind, up, extra, self.name(key), number if isinstance(number, int) else 0, stop, bool(v.get("bInverseCondition")), float(first), float(second)) + P("<h", self.classes.index(c) if own else -1)
        known = self.kinds_of(c) if own else {}
        keep = [(n, self.fit(known[n], x)) for n, x in v.items() if n in known]
        return out + (self.set(c, [(n, x) for n, x in keep if x is not None]) if own else P("<H", 0))
