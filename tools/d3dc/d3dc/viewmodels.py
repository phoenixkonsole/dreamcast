"""Hands and weapons in the player's view, people and monsters: they get more
than the other models.

- Textures up to 512x512 for what the player holds, for heads and monsters.
- The normal maps, which the renderer cannot use at run time, are worked into
  the colors. What the player holds is always seen from the same side and is
  lit from above and behind the player. People are lit from above and a little
  from the front, the same for left and right. Only the difference to the
  smooth surface goes into the texture, the lights of the map come from the
  vertex colors as before.
- Skin gets rounder outlines: edges that bend are split, the new vertices lie
  on the curve that the normals describe (PN triangles).
"""

from __future__ import annotations


import re
from dataclasses import dataclass

import numpy as np

from . import anims, images, md5mesh

VERSION = 3
SIZE = 512
BORDER = 12
# x forward, y left, z up
@dataclass
class Style:
    light: tuple        # direction to the light
    eye: tuple          # and to the viewer
    ambient: float
    contrast: float     # more than physics, there is no second light that shows the relief
    gloss: float


VIEW = Style((-0.55, 0.25, 0.8), (-1, 0, 0), 0.35, 1.6, 0.35)
PEOPLE = Style((0.5, 0, 0.85), (1, 0, 0.2), 0.45, 1.5, 0.2)
SKIN = ("models/characters/player/arm", "models/weapons/berserk/fist", "models/weapons/hands/")
# how far the curve has to leave the straight edge to split it: about one
# pixel for a hand in front of the camera
BEND = 0.045
HEAD_BEND = 0.08        # seen from farther away
_PEOPLE = re.compile(r"^models/md5/(characters|chars|heads|monsters)/")
_HEAD = re.compile(r"/z?heads/")


def is_view(name: str) -> bool:
    return "_view/" in name.lower() and name.lower().endswith(".md5mesh")


def is_person(name: str) -> bool:
    return bool(_PEOPLE.match(name.lower())) and name.lower().endswith(".md5mesh")


@dataclass
class Job:
    """how to work the relief into one diffuse image"""
    bump: object        # image programs
    specular: object
    parts: list         # (positions, triangles, st)
    style: Style
    limit: int          # size of the texture


def matrices(joints) -> np.ndarray:
    """3x4 for each (t, q xyz), w is negative as in the text files"""
    mats = np.zeros((len(joints), 3, 4))
    for i, (t, (x, y, z)) in enumerate(joints):
        w = -(abs(1.0 - (x * x + y * y + z * z)) ** 0.5)
        mats[i, :, :3] = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                          [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                          [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
        mats[i, :, 3] = t
    return mats


def first_frame(a: anims.MD5Anim) -> np.ndarray:
    """joint matrices of the first frame"""
    local = a.base.astype(np.float64).copy()
    for i, (_, _, bits, first) in enumerate(a.joints):
        for k in range(6):
            if bits >> k & 1:
                local[i, k] = a.frames[0, first]
                first += 1
    mats = matrices([(j[:3], j[3:]) for j in local])
    for i, (_, parent, _, _) in enumerate(a.joints):
        if parent >= 0:
            p = mats[parent]
            mats[i] = np.concatenate([p[:, :3] @ mats[i, :, :3], (p[:, :3] @ mats[i, :, 3] + p[:, 3])[:, None]], 1)
    return mats


def positions(me: md5mesh.Mesh, mats: np.ndarray) -> np.ndarray:
    start = np.concatenate([[0], np.cumsum(me.per_vertex.astype(np.int64))[:-1]])
    return np.add.reduceat(np.einsum("nij,nj->ni", mats[me.joint], me.scaled.astype(np.float64)), start, axis=0)


def _pose(vfs, name: str, m: md5mesh.MD5Mesh) -> np.ndarray:
    folder = name.rsplit("/", 1)[0] + "/"
    idle = sorted((e.name for e in vfs.files(folder, ".md5anim")
                   if ("idle" in e.name.lower() if is_view(name) else
                       e.name.lower().rsplit("/", 1)[1] in ("idle.md5anim", "idle1.md5anim", "stand.md5anim"))),
                  key=lambda n: (len(n), n))
    for n in idle:
        a = anims.parse_md5anim(vfs.read(n))
        if a.num_frames and [j[0].decode("latin-1") for j in a.joints] == [j[0] for j in m.joints]:
            return first_frame(a)
    mats = matrices([(t, q) for _, _, t, q in m.joints])
    if is_view(name) and np.concatenate([positions(me, mats) for me in m.meshes])[:, 0].mean() < 0:
        mats[:, :2] *= -1       # exported looking back, the animations turn it
    return mats


def skins(vfs) -> dict[str, set]:
    """material -> materials that skins put in its place"""
    out: dict[str, set] = {}
    for e in vfs.files("skins/", ".skin"):
        text = re.sub(r"//[^\n]*|/\*.*?\*/", " ", vfs.read(e.name).decode("latin-1"), flags=re.S).lower()
        for body in re.findall(r"\{([^}]*)\}", text):
            words = [w.strip('"') for w in re.findall(r'"[^"]*"|\S+', body)]
            for a, b in zip(words[::2], words[1::2]):
                if a != "model" and a != b:
                    out.setdefault(a, set()).add(b)
    return out


def surfaces(vfs) -> dict[str, list]:
    """material -> [(name of the model, (positions, triangles, st))]"""
    out: dict[str, list] = {}
    for e in vfs.files("models/", ".md5mesh"):
        if is_view(e.name) or is_person(e.name):
            m = md5mesh.parse_md5mesh(vfs.read(e.name))
            mats = _pose(vfs, e.name, m)
            for me in m.meshes:
                if len(me.tris) > 50:      # no muzzle flashes and displays
                    out.setdefault(me.shader.lower(), []).append(
                        (e.name, (positions(me, mats), me.tris.astype(np.int64), me.st)))
    changed = {}
    for a, others in skins(vfs).items():
        for b in others:
            if a in out:
                changed.setdefault(b, []).extend(out[a])
    for b, parts in changed.items():
        out.setdefault(b, []).extend(parts)
    return out


def _repeats(part) -> bool:
    """Cloth and chain mail whose picture repeats all over the body: one
    texel lies at many places, there is no light that suits all of them."""
    uv = part[2][part[1]]
    return ((uv.max(1) - uv.min(1)).max(1) > 1).mean() > 0.1


def detail_jobs(vfs, mats: dict, normal_size: int = 256) -> dict[str, Job]:
    """by the diffuse image in lower case"""
    found: dict[str, tuple] = {}
    for shader, parts in surfaces(vfs).items():
        mat = mats.get(shader)
        stage = {s.blend: s.image for s in reversed(mat.stages) if s.image is not None} if mat else {}
        if "diffusemap" in stage and "bumpmap" in stage:
            found.setdefault(str(stage["diffusemap"]).lower(), (stage["bumpmap"], stage.get("specularmap"), []))[2] \
                .extend(parts)
    jobs = {}
    for image, (bump, specular, parts) in found.items():
        view = [p for n, p in parts if is_view(n)]
        big = view or any(_HEAD.search(n.lower()) or "/monsters/" in image for n, _ in parts)
        # the same surface may come from many models
        same = {(len(p[0]), len(p[1])): p for p in (view or [p for _, p in parts])}
        same = {k: p for k, p in same.items() if not _repeats(p)}
        if not same:
            continue
        jobs[image] = Job(bump, specular, list(same.values()), VIEW if view else PEOPLE,
                          max(SIZE, normal_size) if big else normal_size)
    return jobs


def _unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def _frames(parts, size: int):
    """normal and tangents of the surface at each texel, for each part that
    covers it, as (y, x, normal, dP/ds, dP/dt)"""
    from .world import smooth_normals
    for pos, tris, st in parts:
        normals = smooth_normals(pos, tris)
        for t in tris:
            uv, p, n = st[t].astype(np.float64), pos[t], normals[t]
            e, d = uv[1:] - uv[0], p[1:] - p[0]
            area = e[0, 0] * e[1, 1] - e[0, 1] * e[1, 0]
            if abs(area) < 1e-9:
                continue
            ds, dt = (d[0] * e[1, 1] - d[1] * e[0, 1]) / area, (d[1] * e[0, 0] - d[0] * e[1, 0]) / area
            # the shift leaves the picture where it repeats
            xy = (uv - np.floor(uv.mean(0))) * size - 0.5
            lo, hi = np.floor(xy.min(0)).astype(int) - 1, np.ceil(xy.max(0)).astype(int) + 2
            x, y = np.meshgrid(np.arange(lo[0], hi[0]), np.arange(lo[1], hi[1]))
            q = xy[1:] - xy[0]
            det = q[0, 0] * q[1, 1] - q[0, 1] * q[1, 0]
            b1 = ((x - xy[0, 0]) * q[1, 1] - (y - xy[0, 1]) * q[1, 0]) / det
            b2 = ((y - xy[0, 1]) * q[0, 0] - (x - xy[0, 0]) * q[0, 1]) / det
            edge = 1.5 / max(np.sqrt(abs(det)), 1.0)       # filtering reads a little beyond the edge
            hit = (b1 >= -edge) & (b2 >= -edge) & (b1 + b2 <= 1 + edge)
            b1, b2 = np.clip(b1[hit], 0, 1), np.clip(b2[hit], 0, 1)
            normal = _unit(n[0] + b1[:, None] * (n[1] - n[0]) + b2[:, None] * (n[2] - n[0]))
            yield y[hit] % size, x[hit] % size, normal, ds, dt


def light_image(diffuse: np.ndarray, bump: np.ndarray, specular: np.ndarray | None, parts,
                style: Style = VIEW) -> np.ndarray:
    """the diffuse image with the relief of the normal map, SIZE x SIZE"""
    from PIL import Image

    def fit(img):
        if img.shape[:2] == (SIZE, SIZE):
            return img[:, :, :4].astype(np.float32)
        return np.stack([np.asarray(Image.fromarray(img[:, :, c].astype(np.float32)).resize((SIZE, SIZE), Image.LANCZOS))
                         for c in range(4)], -1)

    out = fit(diffuse)
    local = _unit((fit(bump)[:, :, :3] - 128) / 127)
    shine = fit(specular)[:, :, :3] if specular is not None else np.zeros((SIZE, SIZE, 3))
    # towards the light and half way to the eye
    light = _unit(np.array(style.light, np.float64))
    half = _unit(light + _unit(np.array(style.eye, np.float64)))
    ratio, gloss, count = np.zeros((SIZE, SIZE)), np.zeros((SIZE, SIZE)), np.zeros((SIZE, SIZE))
    for y, x, n, ds, dt in _frames(parts, SIZE):
        s = _unit(ds - n * (n @ ds)[:, None])
        t = _unit(dt - n * (n @ dt)[:, None])
        b = local[y, x]
        bent = _unit(s * b[:, :1] + t * b[:, 1:2] + n * b[:, 2:])

        def lit(v):
            return style.ambient + (1 - style.ambient) * np.clip(0.5 + 0.5 * (v @ light), 0, 1) ** 1.5
        # relief that faces away from the player is as strong as in the light;
        # the angle to the surface darkens cracks from every side
        np.add.at(ratio, (y, x), lit(bent) / lit(n) * (0.55 + 0.45 * np.clip(b[:, 2], 0, 1)))
        np.add.at(gloss, (y, x), np.clip(bent @ half, 0, 1) ** 12)
        np.add.at(count, (y, x), 1)
    used = count > 0
    ratio = np.where(used, ratio / np.maximum(count, 1), 1)
    ratio /= ratio[used].mean() if used.any() else 1
    gloss /= np.maximum(count, 1)
    ratio = np.clip(ratio ** style.contrast, 0.25, 1.9)
    out[:, :, :3] = np.clip(out[:, :, :3] * ratio[:, :, None] + style.gloss * shine * gloss[:, :, None], 0, 255)
    # only a border: other models may use the rest of the picture
    near = used
    for _ in range(BORDER):
        near = near | np.roll(near, 1, 0) | np.roll(near, -1, 0)
        near = near | np.roll(near, 1, 1) | np.roll(near, -1, 1)
    return np.where(near[:, :, None], fill(out, used), out)


def fill(img: np.ndarray, used: np.ndarray) -> np.ndarray:
    """Continue the colors into the unused area: its background would shine
    through at the seams, more so in the smaller mipmaps."""
    if used.all() or not used.any():
        return img
    if len(used) == 1:
        return img
    n = len(used) // 2
    weight = used.astype(np.float64)
    sums = (img * weight[:, :, None]).reshape(n, 2, n, 2, 4).sum((1, 3))
    count = weight.reshape(n, 2, n, 2).sum((1, 3))
    small = fill(sums / np.maximum(count, 1)[:, :, None], count > 0)
    return np.where(used[:, :, None], img, small.repeat(2, 0).repeat(2, 1)).astype(img.dtype)


def convert(vfs, expr, job: Job) -> tuple[np.ndarray, int]:
    """image and the size its texture may have"""
    diffuse = images.evaluate_with_precompressed(vfs, expr)
    try:
        spec = images.evaluate_with_precompressed(vfs, job.specular) if job.specular is not None else None
        bump = images.evaluate(vfs, job.bump)
    except images.MissingImage:
        return diffuse, job.limit
    return light_image(diffuse, bump, spec, job.parts, job.style), \
        min(job.limit, max(diffuse.shape[:2] + bump.shape[:2]))


def smooth_skin(m: md5mesh.MD5Mesh, name: str = "") -> md5mesh.MD5Mesh:
    """Split the bent edges of the player's hands or, in the model of a head,
    of the face once."""
    head = bool(_HEAD.search(name.lower()))
    if not head and not is_view(name):
        return m

    def skin(me):
        return len(me.tris) > 200 and not any(x in me.shader.lower() for x in ("helmet", "chainmail")) if head else me.shader.lower().startswith(SKIN)
    mats = matrices([(t, q) for _, _, t, q in m.joints])
    return md5mesh.MD5Mesh(m.joints, [_smooth(me, mats, HEAD_BEND if head else BEND) if skin(me) else me
                                      for me in m.meshes])


def _smooth(me: md5mesh.Mesh, mats: np.ndarray, bend: float) -> md5mesh.Mesh:
    from .world import smooth_normals
    pos, tris = positions(me, mats), me.tris.astype(np.int64)
    normals = smooth_normals(pos, tris)
    # vertices along the seams of the texture are there twice
    _, same = np.unique(np.round(pos, 3), axis=0, return_inverse=True)
    same = same.reshape(-1)
    sides: dict[tuple, int] = {}
    for t in tris:
        for k in range(3):
            key = tuple(sorted((int(same[t[k]]), int(same[t[(k + 1) % 3]]))))
            sides[key] = sides.get(key, 0) + 1
    start = np.concatenate([[0], np.cumsum(me.per_vertex.astype(np.int64))])
    st, count = list(me.st), list(me.per_vertex)
    scaled, joint = [me.scaled], [me.joint]
    middle: dict[tuple, int] = {}

    def split(a, b):
        """index of the new vertex, or -1"""
        a, b = (a, b) if same[a] < same[b] else (b, a)
        if (a, b) not in middle:
            middle[a, b] = -1
            d = pos[b] - pos[a]
            move = -((d @ normals[a]) * normals[a] - (d @ normals[b]) * normals[b]) / 8
            if np.linalg.norm(move) > bend and normals[a] @ normals[b] > 0.2 and \
                    sides[tuple(sorted((int(same[a]), int(same[b]))))] > 1:
                w = np.concatenate([me.scaled[start[a]:start[a + 1]], me.scaled[start[b]:start[b + 1]]]) / 2
                j = np.concatenate([me.joint[start[a]:start[a + 1]], me.joint[start[b]:start[b + 1]]])
                # one weight per joint
                merged = np.zeros((len(np.unique(j)), 4), np.float64)
                for i, one in enumerate(np.unique(j)):
                    merged[i] = w[j == one].sum(0)
                    merged[i, :3] += merged[i, 3] * (mats[one, :, :3].T @ move)
                middle[a, b] = len(st)
                st.append((me.st[a] + me.st[b]) / 2)
                count.append(len(merged))
                scaled.append(merged.astype(np.float32))
                joint.append(np.unique(j).astype(np.uint16))
        return middle[a, b]

    out = []
    for t in tris:
        a, b, c = (int(i) for i in t)
        m = [split(a, b), split(b, c), split(c, a)]
        num = sum(i >= 0 for i in m)
        if num == 3:
            out += [(a, m[0], m[2]), (m[0], b, m[1]), (m[2], m[1], c), (m[0], m[1], m[2])]
            continue
        while num and (m[0] < 0 or num == 2 and m[1] < 0):      # split edges first
            a, b, c, m = b, c, a, m[1:] + m[:1]
        if num == 2:
            out += [(a, m[0], c), (m[0], m[1], c), (m[0], b, m[1])]
        elif num == 1:
            out += [(a, m[0], c), (m[0], b, c)]
        else:
            out.append((a, b, c))
    return md5mesh.Mesh(me.shader, np.array(st, np.float32), np.array(count, np.uint16), np.array(out, np.uint32),
                        np.concatenate(scaled), np.concatenate(joint))
