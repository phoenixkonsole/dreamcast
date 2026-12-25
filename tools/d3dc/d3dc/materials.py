"""Material declaration parser (materials/*.mtr).

Only the parts the Dreamcast renderer can use are kept: the interaction maps
(diffuse / bump / specular), simple blend stages, and a handful of global
flags. Everything else is recorded as 'unsupported' so the converter can
report what had to be simplified.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field

from .lexer import Token, TokenStream, tokenize

# decl type keywords that may appear in .mtr files but are not materials
NON_MATERIAL_DECLS = {"table", "skin", "sound", "entitydef", "particle", "fx",
                      "af", "pda", "video", "audio", "email", "model"}

GLOBAL_FLAGS = {"translucent", "twosided", "nonsolid", "noshadows", "noselfshadow",
                "forceopaque", "nooverlays", "nofragment", "polygonoffset",
                "mirror", "decal_macro", "lightfalloffimage"}


# stage keywords the engine has to evaluate
MOVING = {"rgb", "rgba", "red", "green", "blue", "alpha", "color", "colored",
          "scroll", "translate", "scale", "centerscale", "shear", "rotate", "vertexcolor"}


@dataclass
class ImageExpr:
    """An image program: a plain image name or func(args...)."""
    func: str | None          # None => plain image
    name: str = ""            # for plain images
    args: list = field(default_factory=list)  # ImageExpr or float

    def __str__(self) -> str:
        if self.func is None:
            return self.name
        return f"{self.func}(" + ", ".join(str(a) for a in self.args) + ")"

    def leaf_images(self) -> list[str]:
        if self.func is None:
            return [self.name]
        out: list[str] = []
        for a in self.args:
            if isinstance(a, ImageExpr):
                out.extend(a.leaf_images())
        return out


@dataclass
class Stage:
    blend: str = "opaque"     # diffusemap/bumpmap/specularmap/blend mode
    image: ImageExpr | None = None
    alpha_test: bool = False
    cube: str = ""            # images of a cube map: env/sky
    camera: bool = False      # it is named _forward, _back ..., not _px, _nx ...
    sky: bool = False         # shown around the viewer
    mask_color: bool = False  # writes the alpha of the frame buffer only
    frames: int = 1           # of a strip of pictures, `scale 1 / frames , 1`
    moving: bool = False      # condition, color or texture matrix, see Animate in dc_world.cpp
    extra: list[str] = field(default_factory=list)


@dataclass
class Material:
    name: str
    source: str
    flags: set[str] = field(default_factory=set)
    stages: list[Stage] = field(default_factory=list)
    is_light: bool = False
    unsupported: set[str] = field(default_factory=set)
    deform: str = ""
    sort: str = ""
    spectrum: str = "0"       # only lights with the same one shine on it
    broken: Material | None = None   # with parm7 = 1, if that is another picture
    gui: str = ""             # guisurf: "entity", "entity2", "entity3" or a .gui file

    def map_of(self, kind: str) -> ImageExpr | None:
        for s in self.stages:
            if s.blend == kind:
                return s.image
        return None


def parse_image_expr(ts: TokenStream) -> ImageExpr:
    tok = ts.next()
    nxt = ts.peek()
    if nxt == "(" and not tok.quoted:
        ts.next()
        args: list = []
        while True:
            p = ts.peek()
            if p == ")":
                ts.next()
                break
            if p == ",":
                ts.next()
                continue
            # numeric argument?
            try:
                float(p)
                args.append(float(ts.next()))
                continue
            except (TypeError, ValueError):
                pass
            args.append(parse_image_expr(ts))
        return ImageExpr(tok.lower(), args=args)
    return ImageExpr(None, name=normalize_image_name(tok))


def normalize_image_name(name: str) -> str:
    name = name.replace("\\", "/")
    base, dot, ext = name.rpartition(".")
    if dot and ext.lower() in ("tga", "dds", "jpg", "png", "pcx"):
        name = base
    return name


def _condition(ts: TokenStream, parm7: str) -> bool:
    """`if ( ... )` of a stage for an entity whose parms were never set, but
    parm7, which the game sets for what is broken or switched. What depends on the time, a table or the sound counts as fulfilled."""
    text, depth = [], 0
    while not ts.eof():
        tok = ts.next().lower()
        depth += (tok == "(") - (tok == ")")
        if m := re.fullmatch(r"parm(\d+)", tok):
            text.append("1.0" if int(m[1]) < 4 else parm7 if int(m[1]) == 7 else "0.0")
        elif re.fullmatch(r"global\d+", tok):
            text.append("0.0")
        elif re.fullmatch(r"[-()+*/%<>=!&|]+", tok):
            text.append(tok)
        elif re.fullmatch(r"\d+\.?\d*|\.\d+", tok):
            text.append(repr(float(tok)))
        else:
            text.append("?")
        if depth == 0:
            break
    expr = "".join(text).replace("&&", " and ").replace("||", " or ")
    try:
        return bool(eval(expr, {"__builtins__": {}}))   # numbers and operators only
    except (SyntaxError, ArithmeticError, TypeError):
        return True


def _parse_stage(tokens: list[Token], parm7: str) -> Stage | None:
    """None: a stage that is only drawn once the game asks for it"""
    st = Stage()
    ts = TokenStream(tokens)
    while not ts.eof():
        tok = ts.next().lower()
        if tok == "if":
            if not _condition(ts, parm7):
                return None
            st.moving = True
        if tok == "blend":
            a = ts.next().lower()
            if ts.peek() == ",":
                ts.next()
                b = ts.next().lower()
                st.blend = f"{a},{b}"
            else:
                st.blend = a
        elif tok == "map":
            st.image = parse_image_expr(ts)
        elif tok in ("cubemap", "cameracubemap"):
            st.extra.append(tok)
            st.camera = tok != "cubemap"
            st.cube = normalize_image_name(ts.next()).lower()
        elif tok == "texgen":
            st.extra.append(tok)
            st.sky |= str(ts.peek()).lower() in ("skybox", "wobblesky")
        elif tok in ("videomap", "soundmap",
                     "remoteRenderMap".lower(), "mirrorrendermap", "fragmentprogram",
                     "vertexprogram", "program"):
            st.extra.append(tok)
        elif tok == "alphatest":
            st.alpha_test = True
        elif tok == "maskcolor":
            st.mask_color = True
        elif tok in MOVING:
            st.moving = True          # the engine evaluates it
            following = [t.lower() for t in tokens[ts.i:ts.i + 5]]
            if tok == "scale" and following[:2] == ["1", "/"] and following[3:] == [",", "1"] and following[2].isdigit():
                st.frames = int(following[2])
    return st


def parse_materials(text: str, source: str = "") -> list[Material]:
    ts = TokenStream(tokenize(text))
    out: list[Material] = []
    while not ts.eof():
        tok = ts.next()
        kind = tok.lower()
        if kind in NON_MATERIAL_DECLS:
            ts.next()                     # decl name
            ts.skip_braced()
            continue
        if kind == "material":
            tok = ts.next()
        if ts.peek() != "{":
            continue                      # stray token, ignore like idDeclManager
        body = ts.skip_braced()
        m = _parse_material_body(str(tok), body, source)
        if any(t.lower() == "parm7" for t in body):
            other = _parse_material_body(str(tok), body, source, "1.0")
            if other.stages != m.stages:
                m.broken = other
        out.append(m)
    return out


def _parse_material_body(name: str, body: list[Token], source: str, parm7: str = "0.0") -> Material:
    m = Material(name=name.replace("\\", "/"), source=source)
    ts = TokenStream(body)
    while not ts.eof():
        tok = ts.next()
        low = tok.lower()
        if tok == "{":
            ts.i -= 1
            if stage := _parse_stage(ts.skip_braced(), parm7):
                m.stages.append(stage)
        elif low in ("diffusemap", "bumpmap", "specularmap"):
            m.stages.append(Stage(blend=low, image=parse_image_expr(ts)))
        elif low in GLOBAL_FLAGS:
            m.flags.add(low)
        elif low in ("lightfalloffimage",):
            parse_image_expr(ts)
        elif low in ("ambientlight", "fogLight".lower(), "blendlight"):
            m.is_light = True
            m.flags.add(low)
        elif low in ("qer_editorimage", "description", "guisurf", "sort",
                     "deform", "spectrum", "renderbump", "decalinfo", "surfacetype"):
            # keyword + argument(s) we do not need; consume one token
            # (deform/decalinfo may take more, harmless to skip later tokens)
            if not ts.eof() and ts.peek() not in ("{", "}"):
                arg = ts.next()
                if low == "guisurf":
                    m.gui = str(arg).lower()
                elif low == "spectrum":
                    m.spectrum = str(arg)
                elif low == "sort":
                    m.sort = str(arg).lower()
                elif low == "deform":
                    m.deform = str(arg).lower()
            if low in ("deform", "guisurf"):
                m.unsupported.add(low)
    for s in m.stages:
        for e in s.extra:
            m.unsupported.add(e)
    return m
