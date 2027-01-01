"""PureReality: what a game shows above the picture (its widgets), as dc/panes.h reads it. (c) 2026 Pascal Papara, GPL v3

For every widget class: the tree with its places, texts, colours, which function fills in what, and the animations."""
import struct

from assets import PakError
from blueprint import Class
from values import Obj, Struct

P = struct.pack
KINDS = {k: i for i, ks in enumerate(("CanvasPanel", "VerticalBox ScrollBox StackBox", "HorizontalBox WrapBox", "Overlay ScaleBox UniformGridPanel GridPanel SafeZone InvalidationBox RetainerBox NamedSlot BackgroundBlur",
                                      "Button CheckBox", "Border", "TextBlock RichTextBlock EditableText EditableTextBox", "Image", "ProgressBar Slider", "Spacer", "SizeBox", "UserWidget", "WidgetSwitcher")) for k in ks.split()}
CANVAS, V, H, OVER, BUTTON, BORDER, TEXT, IMAGE, BAR, SPACER, SIZE, USER, SWITCH = range(13)
FILLED = {"Text": 0, "Percent": 1, "Visibility": 2, "ColorAndOpacity": 3, "bIsEnabled": 4, "FillColorAndOpacity": 3, "Brush": 5}
ALIGN = ("Fill", "Left", "Center", "Right")
WHITE = (1.0, 1.0, 1.0, 1.0)


def pick(v, *names):
    for n in names:
        v = v.get(n) if isinstance(v, dict) else v.f.get(n) if isinstance(v, Struct) else None
    return v


def numbers(v, names, usual):
    return [float(x) if isinstance(x, (int, float)) else u for x, u in zip((pick(v, n) for n in names), usual)] if v is not None else list(usual)


def side(v, usual):
    s = str(v).rsplit("_", 1)[-1] if v is not None else usual
    return {"Top": 1, "Bottom": 3}.get(s, ALIGN.index(s) if s in ALIGN else 0)


class Panes:
    """Part of game.Game"""
    def widgets(self, c):
        """The tree a widget class makes, or nothing if it has none"""
        for x in c.chain():
            if not isinstance(x, Class) or not x.package:
                continue
            l = x.package
            tree = next((i for i, e in enumerate(l.package.exports, 1) if l.kind(i) == "WidgetTree" and l.package.name_of(e.outer) == x.name), 0)
            root = self.values(l.name, tree).get("RootWidget") if tree else None
            if root is not None:
                return self._widgets(c, x, l, root)
        return P("<HH", 0, 0)

    def _widgets(self, c, x, l, root):
        rows, at = [], {}

        def put(o, slot, up):
            i = self.at(l, o)
            if not i or i in at or len(rows) > 250:
                return
            at[i] = len(rows)
            rows.append((i, slot, up))
            here = at[i]
            v = self.values(l.name, i)
            slots = v.get("Slots") or [s for s in (v.get("ContentSlot"),) if s]
            for s in slots:
                k = self.at(l, s)
                w = self.values(l.name, k) if k else {}
                if w.get("Content") is not None:
                    put(w["Content"], k, here)
        put(root, 0, -1)
        home = next(i for i, e in enumerate(l.package.exports, 1) if e.name == x.name and l.kind(i).endswith("GeneratedClass"))
        filled, told = {}, self.values(l.name, home)
        for b in told.get("Bindings") or []:
            segments = pick(b, "SourcePath", "Segments") or []
            f = next((n for n in [str(pick(s, "Name")) for s in segments[-1:]] + [str(b.f.get("FunctionName"))] if c.find(n)), None)
            plain = len(segments) == 1 and str(pick(segments[0], "Name"))       # a variable instead of a function
            if not f and plain and b.f.get("PropertyName") in FILLED and plain in self.kinds_of(c):
                filled.setdefault(str(b.f["ObjectName"]).lower(), []).append((FILLED[b.f["PropertyName"]] | 16, self.name(plain)))
            if f and b.f.get("PropertyName") in FILLED:
                filled.setdefault(str(b.f["ObjectName"]).lower(), []).append((FILLED[b.f["PropertyName"]], self.name(f)))
        out = P("<H", len(rows))
        for i, slot, up in rows:
            out += self._widget(c, l, i, slot, up, filled.get(l.package.exports[i - 1].name.lower(), []))
        names = {l.package.exports[i - 1].name.lower(): k for i, k in at.items()}
        clips = [y for y in (self._clip(l, a, names, c) for a in told.get("Animations") or []) if y]
        return out + P("<H", len(clips)) + b"".join(clips)

    def _widget(self, c, l, i, slot, up, filled):
        v, s, kind, name = self.values(l.name, i), self.values(l.name, slot) if slot else {}, l.kind(i), l.package.exports[i - 1].name
        own = l.object(i).cls
        what = USER if isinstance(own, Class) and own.package else KINDS.get(kind, OVER)
        cls = own if what == USER else self.native(kind)
        over = l.kind(up_slot) if (up_slot := slot) else ""
        if over == "CanvasPanelSlot":
            d = s.get("LayoutData")
            place = numbers(pick(d, "Offsets"), ("Left", "Top", "Right", "Bottom"), (0, 0, 100, 30)) if pick(d, "Offsets") is not None else [0, 0, 100, 30]
            place += numbers(pick(d, "Anchors", "Minimum"), "XY", (0, 0)) + numbers(pick(d, "Anchors", "Maximum"), "XY", (0, 0)) + numbers(pick(d, "Alignment"), "XY", (0, 0))
            flags = bool(s.get("bAutoSize")), 0, 0
        else:
            rule = str(pick(s.get("Size"), "SizeRule") or "")
            fill = float(pick(s.get("Size"), "Value") or 1.0) if rule.endswith("Fill") else 0.0
            place = numbers(s.get("Padding"), ("Left", "Top", "Right", "Bottom"), (4, 2, 4, 2) if over in ("ButtonSlot", "BorderSlot") else (0,) * 4) + [fill] + [0.0] * 5
            usual = "Center" if over == "ButtonSlot" else "Left" if over == "OverlaySlot" else "Fill"
            flags = 0, side(s.get("HorizontalAlignment"), usual), side(s.get("VerticalAlignment"), "Top" if over == "OverlaySlot" else usual)
        rgba = lambda x: numbers(x.f.get("SpecifiedColor") if isinstance(x, Struct) and "SpecifiedColor" in x.f else x if isinstance(x, Struct) and x.kind == "LinearColor" else None, "RGBA", WHITE)
        colour, second, brush = WHITE, WHITE, v.get("Brush")
        if what == TEXT:
            colour = rgba(v.get("ColorAndOpacity"))
        elif what == IMAGE:
            tint = rgba(pick(brush, "TintColor"))
            colour = [a * b for a, b in zip(rgba(v.get("ColorAndOpacity")), tint)]
        elif what == BAR:
            colour, second = numbers(v.get("FillColorAndOpacity"), "RGBA", (0, .5, 1, 1)), rgba(v.get("ColorAndOpacity"))
            style = v.get("WidgetStyle")
            brush = pick(style, "FillImage")
        elif what == BUTTON:
            colour = rgba(v.get("BackgroundColor"))
            brush = pick(v.get("WidgetStyle"), "Normal")
        elif what == BORDER:
            colour, brush = rgba(v.get("BrushColor")), v.get("Background")
        elif kind == "BackgroundBlur":
            colour, what = (0, 0, 0, .45), BORDER
        wide = {SPACER: numbers(v.get("Size"), "XY", (1, 1)), IMAGE: numbers(pick(brush, "ImageSize"), "XY", (32, 32)), SIZE: [float(v.get("WidthOverride") or 0), float(v.get("HeightOverride") or 0)],
                SWITCH: [float(v.get("ActiveWidgetIndex") or 0), 0.0]}.get(what, [0.0, 0.0])
        look = self._look(l, pick(brush, "ResourceObject"))
        if what == IMAGE and look < 0 and str(pick(brush, "DrawAs") or "").endswith("NoDrawType"):
            colour = (0, 0, 0, 0)
        size = pick(v.get("Font"), "Size")
        just = str(v.get("Justification", "Left")).rsplit(":", 1)[-1]
        var = name if name in self.kinds_of(c) else "None"
        out = P("<BhHHH", what, up, self.name(var), self.classes.index(cls), self.name(name)) + P("<10f3B", *place, *map(int, flags))
        out += P("<8f3fBBh", *colour, *second, float(size or 24), *wide, ALIGN.index(just) if just in ALIGN else 0, bool(v.get("AutoWrapText")), look)
        out += P("<B", len(filled)) + b"".join(P("<BH", *f) for f in filled)
        known = self.kinds_of(cls)
        keep = {n: v[n] for n in ("Text", "Percent", "bIsEnabled", "RenderOpacity") if n in v and n in known}
        if v.get("Visibility") is not None:
            keep["Visibility"] = self.number(v["Visibility"]) if isinstance(v["Visibility"], str) else v["Visibility"]
        if what == USER:
            keep.update({n: self.fit(known[n], x) for n, x in v.items() if n in known and n not in keep and n != "Slot" and not isinstance(x, (Obj, list))})
        return out + self.set(cls, [(n, x) for n, x in keep.items() if x is not None])

    def _look(self, l, o):
        """A material for a picture on the screen, or -1"""
        ref = self.home(o) if isinstance(o, Obj) else None
        if not ref:
            return -1
        try:
            q = self.loader.load(ref[0])
            i = next((i for i, e in enumerate(q.package.exports, 1) if e.name == ref[1]), 0)
            if i and not q.kind(i).startswith("Texture"):
                m = self.scene.looks(ref)
                ref = m.texture if m and m.texture and m.texture[0] else None
            return self.scene.sign(ref) if ref else -1
        except PakError as e:
            self.note(f"picture {ref[1]}: {e}")
            return -1

    # -------------------------------------------------------------- animations
    def _keys(self, v, tick):
        """A curve of a sequence, the older and the newer form"""
        keys = []
        if isinstance(v, Struct):
            if v.f.get("Keys"):
                keys = [k.f for k in v.f["Keys"]]
                keys = [(k.get("InterpMode", 0), k.get("Time", 0.0), k.get("Value", 0.0), k.get("ArriveTangent", 0.0), k.get("LeaveTangent", 0.0)) for k in keys]
            elif v.f.get("Times"):
                for t, k in zip(v.f["Times"], v.f.get("Values") or []):
                    g = pick(k, "Tangent")
                    keys.append((k.f.get("InterpMode", 0), float(pick(t, "Value") if isinstance(t, Struct) else t) / tick, k.f.get("Value", 0.0), (pick(g, "ArriveTangent") or 0.0) * tick, (pick(g, "LeaveTangent") or 0.0) * tick))
            elif isinstance(v.f.get("DefaultValue"), (int, float)) and (v.f.get("bHasDefaultValue") or v.f["DefaultValue"]):
                keys = [(1, 0.0, v.f["DefaultValue"], 0.0, 0.0)]
        how = lambda m: m if isinstance(m, int) else {"RCIM_Linear": 0, "RCIM_Constant": 1}.get(str(m).rsplit(":", 1)[-1], 2)
        return P("<H", len(keys)) + b"".join(P("<B4f", how(k[0]), *map(float, k[1:])) for k in keys), max((k[1] for k in keys), default=0.0)

    def _clip(self, l, o, names, c):
        i = self.at(l, o)
        v = self.values(l.name, i) if i else {}
        k = self.at(l, v.get("MovieScene"))
        if not k:
            return None
        m = self.values(l.name, k)
        rate = pick(m.get("TickResolution"), "Numerator")
        tick = float(rate) / float(pick(m["TickResolution"], "Denominator") or 1) if rate else 1.0
        who = {str(pick(b, "AnimationGuid", "Hex")): (names.get(str(b.f.get("WidgetName")).lower(), 0 if b.f.get("bIsRootWidget") else -1), str(b.f.get("SlotWidgetName", "None"))) for b in v.get("AnimationBindings") or []}
        tracks, longest = [], 0.0
        for b in m.get("ObjectBindings") or []:
            at, slot = who.get(str(pick(b, "ObjectGuid", "Hex")), (-1, "None"))
            for t in b.f.get("Tracks") or []:
                j = self.at(l, t)
                if not j or at < 0 or slot != "None":
                    continue
                w = self.values(l.name, j)
                prop = str(w.get("PropertyName", "")).split(".")[0]
                for s in w.get("Sections") or []:
                    z = self.values(l.name, self.at(l, s))
                    if "ColorTrack" in l.kind(j) and prop in ("ColorAndOpacity", "FillColorAndOpacity", "BackgroundColor", "BrushColor"):
                        what, curves = 0, [z.get(n + "Curve") for n in ("Red", "Green", "Blue", "Alpha")]
                    elif "FloatTrack" in l.kind(j) and prop in ("RenderOpacity", "Percent"):
                        what, curves = 1 if prop == "RenderOpacity" else 3, [z.get("FloatCurve")]
                    elif "TransformTrack" in l.kind(j):
                        old = z.get("Translation")
                        what, curves = 2, (old if isinstance(old, list) else [old, z.get("Translation[1]")])[:2]
                    else:
                        continue
                    data = [self._keys(x, tick) for x in curves]
                    longest = max([longest, *(e for _, e in data)])
                    tracks.append(P("<hBB", at, what, len(data)) + b"".join(d for d, _ in data))
        span = m.get("PlaybackRange")
        low, high = pick(span, "LowerBound", "Value"), pick(span, "UpperBound", "Value")
        low, high = (pick(x, "Value") if isinstance(x, Struct) else x for x in (low, high))
        if isinstance(high, (int, float)) and high > (low or 0):
            longest = (high - (low or 0)) / tick
        name = str(v.get("DisplayLabel") or l.package.exports[i - 1].name.removesuffix("_INST"))
        return P("<HfB", self.name(name), longest, len(tracks)) + b"".join(tracks)
