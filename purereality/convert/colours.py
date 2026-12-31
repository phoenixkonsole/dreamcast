"""PureReality: works out what a material looks like, if the game still carries how its colour is calculated (many do). The graph runs once for
every point of a picture; what only the running game knows (time, distance, where one looks from) gets a usual value. (c) 2026 Pascal Papara, GPL v3"""
import numpy as np

from assets import Asset, PakError, _parameter, _ref_of, texture
from values import Obj, Struct

NEUTRAL = {"Time": 0.0, "Fresnel": .25, "PixelDepth": 500.0, "SceneDepth": 1000.0, "Noise": .5, "SphereMask": 1.0, "TwoSidedSign": 1.0, "VertexColor": 1.0, "ParticleColor": 1.0, "ObjectRadius": 100.0,
           "PerInstanceRandom": .5, "PerInstanceFadeAmount": 1.0, "DistanceCullFade": 1.0, "ParticleRelativeTime": .3, "ParticleRandom": .5}
AROUND = {"VertexNormalWS": (0, 0, 1), "PixelNormalWS": (0, 0, 1), "CameraVectorWS": (0, 0, 1), "ReflectionVectorWS": (0, 0, 1), "LightVector": (0, 0, 1), "WorldPosition": (0, 0, 0), "CameraPositionWS": (0, 0, 200),
          "ObjectPositionWS": (0, 0, 0), "ActorPositionWS": (0, 0, 0)}


class Unknown(Exception):
    pass


def _full(*c):
    return np.array(c, np.float32).reshape(1, 1, -1)


def _wide(*all_):
    """The same number of channels: a single one stands for all"""
    n = max(a.shape[2] for a in all_)
    return [np.repeat(a, n, 2) if a.shape[2] == 1 else a if a.shape[2] == n else np.concatenate([a, np.zeros((*a.shape[:2], n - a.shape[2]), np.float32)], 2) for a in all_]


class Graph:
    def __init__(self, loader, path, name, size=128, moment=0.0):
        """moment: how far along what changes with time is, 0 to 1"""
        self.loader, self.size, self.moment = loader, size, moment
        self.scalars, self.vectors, self.pictures, self.switches = {}, {}, {}, {}
        self.depth, self.done, self.images = 0, {}, {}
        a = Asset(loader, path, name)
        for _ in range(8):
            if "MaterialInstance" not in a.kind:
                break
            v = a.values
            for s in v.get("ScalarParameterValues", []):
                self.scalars.setdefault(_parameter(s), s.f.get("ParameterValue", 0.0))
            for s in v.get("VectorParameterValues", []):
                c = s.f.get("ParameterValue")
                if isinstance(c, Struct):
                    self.vectors.setdefault(_parameter(s), [c.f.get(k, 0.0) for k in "RGBA"])
            for s in v.get("TextureParameterValues", []):
                t = _ref_of(a, s.f.get("ParameterValue"))
                if t:
                    self.pictures.setdefault(_parameter(s), t)
            fixed = v.get("StaticParameters")
            for s in (fixed.f.get("StaticSwitchParameters") or []) if isinstance(fixed, Struct) else []:
                if s.f.get("bOverride"):
                    self.switches.setdefault(_parameter(s), bool(s.f.get("Value")))
            up = _ref_of(a, v.get("Parent"))
            if not up or not up[0]:
                raise Unknown("no parent")
            a = Asset(loader, *up)
        self.root = a
        if a.kind != "Material":
            raise Unknown(a.kind)
        self.blend = str(a.values.get("BlendMode", ""))
        y, x = np.mgrid[0:size, 0:size].astype(np.float32)
        self.uv = np.stack([(x + .5) / size, (y + .5) / size], 2)

    # ---------------------------------------------------------- the results
    def result(self, *names):
        """The first of these that is calculated, as an array, or None"""
        for n in names:
            i = self.root.values.get(n)
            if isinstance(i, Struct) and isinstance(i.f.get("Expression"), Obj):
                return self.input(self.root, i, {})
            if isinstance(i, Struct) and i.f.get("UseConstant"):
                c = i.f.get("Constant")
                return _full(*[c.f.get(k, 0) / 255 for k in "RGB"]) if isinstance(c, Struct) else _full(float(c or 0))
        return None

    # ------------------------------------------------------------- the graph
    def input(self, a, i, frame, usual=None):
        o = i.f.get("Expression") if isinstance(i, Struct) else None
        if not isinstance(o, Obj):
            if usual is None:
                raise Unknown("an input is open")
            return usual if isinstance(usual, np.ndarray) else _full(usual)
        v = self.value(a, o, i.f.get("OutputIndex", 0) or 0, frame)
        if i.f.get("Mask"):
            keep = [k for k, c in enumerate("RGBA") if i.f.get("Mask" + c) and k < v.shape[2]]
            v = v[:, :, keep] if keep and v.shape[2] > 1 else v
        return v

    def value(self, a, o, out, frame):
        l = a.loaded
        if not hasattr(l, "numbers"):
            l.numbers = {l.object(i): i for i in range(1, len(l.package.exports) + 1)}
        i = l.numbers.get(o, 0)
        if not i:
            raise Unknown(f"{o.name} is somewhere else")
        key = (l.name, i, out, id(frame))
        if key not in self.done:
            self.depth += 1
            if self.depth > 90:
                raise Unknown("too deep")
            v = l.tagged(l.body(i))
            r = np.asarray(self.node(a, l.kind(i).removeprefix("MaterialExpression"), v, out, frame), np.float32)
            self.done[key] = frame, np.nan_to_num(r, nan=0, posinf=1e6, neginf=-1e6)      # frame stays alive with it
            self.depth -= 1
        return self.done[key][1]

    @staticmethod
    def pick(v, out):
        """Which way out of a colour: all of it, or one part"""
        return v if v.shape[2] == 1 else v[:, :, :3] if not out else v[:, :, min(out, v.shape[2]) - 1:][:, :, :1] if out < 5 else v

    def sample(self, a, v, uv, out):
        t = self.pictures.get(str(v.get("ParameterName", ""))) or _ref_of(a, v.get("Texture"))
        if not t or not t[0]:
            raise Unknown("no texture")
        uv = np.broadcast_to(_wide(uv, np.zeros((1, 1, 2), np.float32))[0][:, :, :2], (self.size, self.size, 2)) if uv.shape[:2] == (1, 1) else uv[:, :, :2]
        far = float(np.median(np.abs(np.diff(uv[:, :, 0], axis=1)))) if uv.shape[1] > 1 else 1
        fine = 1024 if 0 < far * 256 < .6 else 256     # only a small part of it is seen, as with many pictures in one
        if (t, fine) not in self.images:
            im = texture(self.loader, *t).image(fine).astype(np.float32) / 255
            q = Asset(self.loader, *t).values
            if q.get("SRGB", True) and not str(q.get("CompressionSettings", "")).endswith(("Normalmap", "Masks", "Grayscale", "Displacementmap")):
                im[..., :3] = im[..., :3] ** 2.2
            self.images[t, fine] = im
        im = self.images[t, fine]
        h, w = im.shape[:2]
        step = max(1, int(np.abs(np.diff(uv[:, :, 0], axis=1)).max(initial=0) * w + .5)) if uv.shape[1] > 1 else 1
        if 1 < step < w:                        # seen from further away
            n = min(step, 16)
            im = im[:h // n * n, :w // n * n].reshape(h // n, n, w // n, n, 4).mean((1, 3))
            h, w = im.shape[:2]
        y, x = np.floor(uv[:, :, 1] * h).astype(int) % h, np.floor(uv[:, :, 0] * w).astype(int) % w
        return self.pick(im[y, x], out)

    def node(self, a, kind, v, out, frame):
        g = lambda n, d=None: self.input(a, v.get(n), frame, d)
        colour = lambda n, d=0.0: [float(v[n].f.get(k, 0)) for k in "RGBA"] if isinstance(v.get(n), Struct) else [d] * 4
        if kind == "Constant":
            return _full(v.get("R", 0.0))
        if kind == "Constant2Vector":
            return self.pick(_full(v.get("R", 0.0), v.get("G", 0.0)), out) if out else _full(v.get("R", 0.0), v.get("G", 0.0))
        if kind in ("Constant3Vector", "Constant4Vector"):
            c = _full(*colour("Constant")[:3 if kind[8] == "3" else 4])
            return c if not out else self.pick(c, out)
        if kind == "ScalarParameter":
            n = str(v.get("ParameterName", ""))
            if self.moment and any(w in n.lower() for w in ("time", "phase", "anim", "frame")) and n not in ("",):
                return _full(self.moment)
            return _full(self.scalars.get(n, v.get("DefaultValue", 0.0)))
        if kind == "VectorParameter":
            return self.pick(_full(*self.vectors.get(str(v.get("ParameterName", "")), colour("DefaultValue"))), out)
        if kind == "DynamicParameter":
            return self.pick(_full(*colour("DefaultValue", 1.0)), out or 1)
        if kind in ("TextureSample", "TextureSampleParameter2D", "ParticleSubUV", "TextureSampleParameterSubUV", "SpriteTextureSampler"):
            uv = g("Coordinates", self.uv)
            t = v.get("TextureObject")
            if isinstance(t, Struct) and isinstance(t.f.get("Expression"), Obj):
                o = self.picture(a, t.f["Expression"], frame)
                return self.sample(o[0], o[1], uv, out)
            return self.sample(a, v, uv, out)
        if kind == "TextureCoordinate":
            return self.uv * np.array([v.get("UTiling", 1.0), v.get("VTiling", 1.0)], np.float32)
        if kind in ("Panner", "Rotator", "BumpOffset", "RotateAboutAxis"):
            return g("Coordinate", self.uv) if kind != "RotateAboutAxis" else _full(0, 0, 0)
        if kind in ("Add", "Subtract", "Multiply", "Divide", "Min", "Max", "Power", "DotProduct", "Distance", "Fmod", "CrossProduct"):
            x = g("A" if kind != "Power" else "Base", v.get("ConstA", 1.0 if kind in ("Subtract", "Divide") else 0.0))
            y = g("B" if kind != "Power" else "Exponent", v.get("ConstB", {"Add": 1.0, "Subtract": 1.0, "Multiply": 1.0, "Divide": 2.0, "Min": 1.0, "Max": 1.0}.get(kind, 0.0)) if kind != "Power" else v.get("ConstExponent", 2.0))
            x, y = _wide(x, y)
            if kind == "DotProduct":
                return (x * y).sum(2, keepdims=True)
            if kind == "Distance":
                return np.sqrt(((x - y) ** 2).sum(2, keepdims=True))
            if kind == "CrossProduct":
                return np.cross(x[:, :, :3], y[:, :, :3])
            return {"Add": lambda: x + y, "Subtract": lambda: x - y, "Multiply": lambda: x * y, "Min": lambda: np.minimum(x, y), "Max": lambda: np.maximum(x, y),
                    "Divide": lambda: x / np.where(np.abs(y) < 1e-6, 1e-6, y), "Power": lambda: np.maximum(x, 0) ** np.clip(y, -64, 64), "Fmod": lambda: np.fmod(x, np.where(y == 0, 1, y))}[kind]()
        if kind == "LinearInterpolate":
            x, y, k = _wide(g("A", v.get("ConstA", 0.0)), g("B", v.get("ConstB", 1.0)), g("Alpha", v.get("ConstAlpha", .5)))
            return x + (y - x) * k
        if kind == "Clamp":
            return np.clip(g("Input"), g("Min", v.get("MinDefault", 0.0)), g("Max", v.get("MaxDefault", 1.0)))
        if kind in ("Saturate", "OneMinus", "Abs", "Floor", "Ceil", "Frac", "SquareRoot", "Sine", "Cosine", "Normalize", "ConstantBiasScale", "Desaturation", "Round", "Sign"):
            x = g("Input", self.uv if kind == "Frac" else None)
            if kind == "Normalize":
                return x / np.maximum(np.sqrt((x ** 2).sum(2, keepdims=True)), 1e-6)
            if kind == "Desaturation":
                k = g("Fraction", 1.0)
                return x + ((x[:, :, :3] * _full(.3, .59, .11)).sum(2, keepdims=True) - x) * k
            if kind in ("Sine", "Cosine"):
                return (np.sin if kind == "Sine" else np.cos)(x * 2 * np.pi / (v.get("Period", 1.0) or 1))
            if kind == "ConstantBiasScale":
                return (x + v.get("Bias", 1.0)) * v.get("Scale", .5)
            return {"Saturate": lambda: np.clip(x, 0, 1), "OneMinus": lambda: 1 - x, "Abs": lambda: np.abs(x), "Floor": lambda: np.floor(x), "Ceil": lambda: np.ceil(x), "Frac": lambda: x - np.floor(x),
                    "SquareRoot": lambda: np.sqrt(np.maximum(x, 0)), "Round": lambda: np.round(x), "Sign": lambda: np.sign(x)}[kind]()
        if kind == "ComponentMask":
            x = g("Input", self.uv)
            keep = [k for k, c in enumerate("RGBA") if v.get(c) and k < x.shape[2]]
            return x[:, :, keep] if keep else x[:, :, :1]
        if kind == "AppendVector":
            x, y = g("A"), g("B")
            h, w = max(x.shape[0], y.shape[0]), max(x.shape[1], y.shape[1])
            return np.concatenate([np.broadcast_to(x, (h, w, x.shape[2])), np.broadcast_to(y, (h, w, y.shape[2]))], 2)[:, :, :4]
        if kind == "If":
            x, y = g("A"), g("B", v.get("ConstB", 0.0))
            big, small = _wide(g("AGreaterThanB"), g("ALessThanB"))
            return np.where(x[:, :, :1] >= y[:, :, :1], big, small)
        if kind in ("StaticSwitch", "StaticSwitchParameter"):
            on = self.switches.get(str(v.get("ParameterName", "")), bool(v.get("DefaultValue", False)))
            if kind == "StaticSwitch" and isinstance(v.get("Value"), Struct) and isinstance(v["Value"].f.get("Expression"), Obj):
                on = bool(g("Value").max() > .5)
            return g("A" if on else "B")
        if kind in ("StaticBool", "StaticBoolParameter"):
            return _full(float(self.switches.get(str(v.get("ParameterName", "")), bool(v.get("Value", v.get("DefaultValue", False))))))
        if kind in ("FeatureLevelSwitch", "QualitySwitch", "ShadingPathSwitch"):
            return g("Default")
        if kind == "DepthFade":
            return g("InOpacity", v.get("OpacityDefault", 1.0))
        if kind == "Custom" and "smoothstep(" in str(v.get("Code", "")) and len(v.get("Inputs") or []) == 3:
            low, high, x = (self.input(a, i.f.get("Input"), frame) for i in v["Inputs"])
            x = np.clip((x - low) / np.maximum(high - low, 1e-6), 0, 1)
            return x * x * (3 - 2 * x)
        if kind == "Reroute":
            return g("Input")
        if kind in ("VertexInterpolator", "Transform", "TransformPosition"):
            return g("Input")
        if kind == "BlackBody":
            t = float(g("Temp").mean())
            return _full(*np.clip(np.array([1.0, (t - 900) / 5000, (t - 2000) / 6000]), 0, 1) * min(1, t / 1000))
        if kind == "LandscapeLayerCoords":
            return self.uv
        if kind == "LandscapeLayerBlend":
            first = (v.get("Layers") or [None])[0]
            if first is None:
                raise Unknown("no layers")
            return self.input(a, first.f.get("LayerInput"), frame)
        if kind == "MaterialFunctionCall":
            return self.call(a, v, out, frame)
        if kind == "FunctionInput":
            given = frame.get("inputs", {}).get(self.hexed(v.get("Id")))
            if given is not None:
                x = given()
                if x is not None:
                    return x
            c = v.get("PreviewValue")
            c = [float(c.f.get(k, 0)) for k in "XYZW"] if isinstance(c, Struct) else [0.0] * 4
            n = {"FunctionInput_Scalar": 1, "FunctionInput_Vector2": 2, "FunctionInput_Vector4": 4}.get(str(v.get("InputType", "")).split("::")[-1], 3)
            return g("Preview", _full(*c[:n]))
        if kind in NEUTRAL:
            return _full(NEUTRAL[kind])
        if kind in AROUND:
            return _full(*AROUND[kind])
        raise Unknown(kind)

    @staticmethod
    def hexed(g):
        return g.f.get("Hex") if isinstance(g, Struct) else None

    def picture(self, a, o, frame):
        """A texture that goes into a function as such: (where it stands, the values of its node)"""
        l = a.loaded
        l.numbers = getattr(l, "numbers", None) or {l.object(i): i for i in range(1, len(l.package.exports) + 1)}
        i = l.numbers.get(o, 0)
        v = l.tagged(l.body(i)) if i else {}
        if l.kind(i) == "MaterialExpressionFunctionInput":
            back = frame.get("objects", {}).get(self.hexed(v.get("Id")))
            if back:
                return back()
            raise Unknown("no texture for a function")
        return a, v

    def call(self, a, v, out, frame):
        ref = _ref_of(a, v.get("MaterialFunction"))
        if not ref or not ref[0]:
            raise Unknown("a function that is not there")
        f = Asset(self.loader, *ref)
        l = f.loaded
        inputs, objects = {}, {}
        for x in v.get("FunctionInputs") or []:
            i = x.f.get("Input")
            if isinstance(i, Struct) and isinstance(i.f.get("Expression"), Obj):
                h = self.hexed(x.f.get("ExpressionInputId"))
                inputs[h] = lambda i=i: self.input(a, i, frame)
                objects[h] = lambda i=i: self.picture(a, i.f["Expression"], frame)
        rows = v.get("FunctionOutputs") or []
        want = self.hexed(rows[out].f.get("ExpressionOutputId")) if out < len(rows) else None
        for i in range(1, len(l.package.exports) + 1):
            if l.kind(i) == "MaterialExpressionFunctionOutput":
                q = l.tagged(l.body(i))
                if want is None or self.hexed(q.get("Id")) == want:
                    return self.input(f, q.get("A"), {"inputs": inputs, "objects": objects})
        raise Unknown(f"{ref[1]}: its way out is not there")


def cut(px):
    """How thick a picture without a mask is meant to be, if it lies on one bright or one black ground; height x width, or None. px: 0 to 1, as on a screen"""
    c = px[..., :3]
    edge = np.concatenate([c[0], c[-1], c[:, 0], c[:, -1]])
    ground = np.median(edge, 0)
    off = np.abs(c - ground).max(2)
    coded = ground.max() > .85 and ground.min() < .15       # pure red and the like: no colour, but numbers for something else
    if .1 < ground.mean() < .85 and not coded or (np.abs(edge - ground).max(1) > .15).mean() > .4 or not .02 < (off > .25).mean() < .97:
        return None
    return np.clip(off / .5, 0, 1)


NAMES = {"black": (.02,) * 3, "white": (.85,) * 3, "silver": (.6,) * 3, "chrome": (.6,) * 3, "gold": (.8, .55, .15), "grey": (.35,) * 3, "gray": (.35,) * 3, "red": (.55, .03, .03), "green": (.06, .4, .07), "blue": (.05, .12, .55),
         "yellow": (.75, .6, .05), "orange": (.8, .3, .03), "purple": (.3, .06, .45), "pink": (.8, .3, .45), "brown": (.2, .1, .05), "grass": (.08, .2, .04), "leaf": (.08, .2, .04), "hay": (.5, .36, .12), "straw": (.5, .36, .12), "wheat": (.5, .36, .12), "wood": (.25, .14, .07), "dirt": (.2, .13, .08),
         "sand": (.55, .42, .25), "water": (.05, .15, .22), "blood": (.1, 0, 0), "metal": (.3,) * 3, "steel": (.4,) * 3, "iron": (.25,) * 3, "stone": (.3,) * 3, "rock": (.3,) * 3, "concrete": (.35,) * 3, "rubber": (.03,) * 3, "skin": (.6, .35, .25), "snow": (.85, .88, .9)}


def by_name(name):
    """A last guess: what the material is called"""
    import re
    words = re.findall(r"[A-Z]?[a-z]+|[A-Z]+(?![a-z])", name)
    n = [w.lower() for w in words]
    for k, c in NAMES.items():
        if k in n or len(k) > 4 and k in name.lower() or name.lower().startswith(k):
            return c
    return None


def screen(v):
    """Light as numbers for the screen, 0 to 255"""
    return (np.clip(v, 0, 1) ** (1 / 2.2) * 255 + .5).astype(np.uint8)


def look(loader, path, name, size=128, moment=0.0):
    """(red green blue, how thick) of a material as pictures of size x size x 3 and x 1, or of 1 x 1 if it is the same everywhere. None: not known"""
    try:
        g = Graph(loader, path, name, size, moment)
        unlit = "Unlit" in str(g.root.values.get("ShadingModel", ""))
        colour = g.result(*(("EmissiveColor", "BaseColor") if unlit else ("BaseColor", "EmissiveColor")))
        thick = g.result("Opacity") if "Translucent" in g.blend or "Decal" in str(g.root.values.get("MaterialDomain", "")) else g.result("OpacityMask") if "Masked" in g.blend else None
        if colour is None:
            return None
        own = g.result("EmissiveColor") if not unlit and "Additive" in g.blend else None
        colour = _wide(colour if own is None else own, _full(0, 0, 0))[0][:, :, :3]
        thick = _full(1.0) if thick is None else thick[:, :, :1]
        same = lambda x: x.mean((0, 1), keepdims=True) if np.ptp(x, (0, 1)).max() < .004 else x
        return same(colour), np.clip(same(thick), 0, 1)
    except (Unknown, PakError, KeyError, ValueError, StopIteration, TypeError, AttributeError, IndexError):
        return None
