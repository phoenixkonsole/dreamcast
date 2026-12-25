"""Skeletal meshes (.skd) and animations (.skc) of the TIKI system."""
import struct

import numpy as np


def text(raw):
    return raw.split(b'\0')[0].decode('latin1')


def matrix(q):
    x, y, z, w = q
    return np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
        [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
        [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


def read_skc(data, frame=0):
    """{channel name: four floats} of one frame"""
    ident, version = struct.unpack_from('<4si', data)
    if ident not in (b'SKAN',) or version not in (13, 14):
        raise ValueError(f'unknown animation format {ident} {version}')
    channels, names, frames = struct.unpack_from('<3i', data, 36)
    offset = struct.unpack_from('<i', data, 48 + 48 * min(frame, frames - 1) + 44)[0]
    values = np.frombuffer(data, '<f4', channels * 4, offset).reshape(-1, 4)
    return {text(data[names + 32 * i:names + 32 * i + 32]).lower(): values[i] for i in range(channels)}


def read_skd(data):
    if data[:4] != b'SKMD':
        raise ValueError('not a skeletal mesh')
    surfaces, bones, bone_at, at = struct.unpack_from('<4i', data, 72)
    skeleton = []
    for _ in range(bones):
        name, parent = text(data[bone_at:bone_at + 32]), text(data[bone_at + 32:bone_at + 64])
        kind, base, channel, refs, end = struct.unpack_from('<5i', data, bone_at + 64)
        skeleton.append((name.lower(), parent.lower(), kind))
        bone_at += end
    meshes = []
    for _ in range(surfaces):
        name = text(data[at + 4:at + 68])
        tris, verts, _, tri_at, vert_at, _, end, _ = struct.unpack_from('<8i', data, at + 68)
        index = np.frombuffer(data, '<i4', tris * 3, at + tri_at).reshape(-1, 3)
        pos, p = [], at + vert_at
        for _ in range(verts):
            *normal, u, v, weights, morphs = struct.unpack_from('<5f2i', data, p)
            p += 28 + 16 * morphs
            pos.append((normal, (u, v), [struct.unpack_from('<if3f', data, p + 20 * k) for k in range(weights)]))
            p += 20 * weights
        meshes.append((name, index, pos))
        at += end
    return skeleton, meshes


def pose(skeleton, channels):
    """World matrix and position of every bone (rotation plus position bones)."""
    done = {}
    for name, parent, _ in skeleton:
        rot = channels.get(f'{name} rot')
        pos = channels.get(f'{name} pos')
        m = matrix(rot) if rot is not None else np.eye(3)
        t = np.array(pos[:3], float) if pos is not None else np.zeros(3)
        if parent in done:
            pm, pt = done[parent]
            m, t = pm @ m, pm @ t + pt
        done[name] = (m, t)
    return [done[name] for name, _, _ in skeleton]


def posed(skeleton, meshes, channels):
    """[(surface name, triangles, positions, uv)]"""
    bones = pose(skeleton, channels)
    result = []
    for name, index, verts in meshes:
        out = np.zeros((len(verts), 3))
        for i, (_, _, weights) in enumerate(verts):
            for bone, weight, *offset in weights:
                m, t = bones[bone]
                out[i] += weight * (m @ np.array(offset) + t)
        result.append((name, index, out, np.array([v[1] for v in verts])))
    return result


def read_collapse(data):
    """Per surface: into which vertex every vertex merges, and at which detail (0 = first)."""
    surfaces, _, _, at = struct.unpack_from('<4i', data, 72)
    out = []
    for _ in range(surfaces):
        _, verts, _, _, _, collapse, end, order = struct.unpack_from('<8i', data, at + 68)
        out.append((np.frombuffer(data, '<i4', verts, at + collapse), np.frombuffer(data, '<i4', verts, at + order)))
        at += end
    return out
