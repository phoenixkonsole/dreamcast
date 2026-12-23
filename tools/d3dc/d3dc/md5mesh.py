"""MD5 meshes (.md5mesh) in the binary form the Dreamcast engine loads
(<file>.md5mesh.dmb, see Model_md5_dc.cpp).

The engine reads the text form as one file into memory (up to 600 KB for the
player) and parses it with temporary lists of weights. The binary form is
read in pieces and holds the weights already the way the engine keeps them:
in vertex order and scaled by their bias (offset * bias, bias), as
idMD5Mesh::ParseMesh computes them.

<file>.dmb layout, little endian:
  "DMB1" u32 version
  u32 numJoints numMeshes
  f32 bounds[2][3] of the bind pose: the engine reads the meshes only when
      the model is drawn, but needs the bounds before
  per joint: u16 length + name, i32 parent, f32 t[3], f32 q[3] (x y z;
      w follows from them, as in the text)
  per mesh:
    u16 length + shader name
    u32 numVerts, f32 st[numVerts][2], u16 weightsPerVertex[numVerts]
    u32 numTris, u32 indexes[numTris][3]
    u32 numWeights, f32 scaledWeights[numWeights][4] (x y z scaled, bias),
        u16 joint[numWeights]
    padding to 4 bytes
"""
from __future__ import annotations

import struct
from dataclasses import dataclass

import numpy as np

from d3dc import lexer

DMB_VERSION = 2


@dataclass
class Mesh:
    shader: str
    st: np.ndarray           # (verts, 2) float32
    per_vertex: np.ndarray   # (verts,) uint16 weights per vertex
    tris: np.ndarray         # (tris, 3) uint32
    scaled: np.ndarray       # (weights, 4) float32, vertex order
    joint: np.ndarray        # (weights,) uint16


@dataclass
class MD5Mesh:
    joints: list             # (name, parent, t[3], q[3])
    meshes: list


def _f(t) -> float:
    return float(t)


def parse_md5mesh(raw: bytes) -> MD5Mesh:
    ts = lexer.TokenStream(lexer.tokenize(raw.decode("latin-1")))

    def expect(s):
        ts.expect(s)

    def vec(n):
        expect("(")
        v = [_f(ts.next()) for _ in range(n)]
        expect(")")
        return v

    expect("MD5Version")
    if int(ts.next()) != 10:
        raise ValueError("MD5Version 10 expected")
    expect("commandline")
    ts.next()
    expect("numJoints")
    num_joints = int(ts.next())
    expect("numMeshes")
    num_meshes = int(ts.next())
    expect("joints")
    expect("{")
    joints = []
    for _ in range(num_joints):
        name = str(ts.next())
        parent = int(ts.next())
        joints.append((name, parent, vec(3), vec(3)))
    expect("}")
    meshes = []
    for _ in range(num_meshes):
        expect("mesh")
        expect("{")
        if ts.peek() == "name":
            ts.next()
            ts.next()
        expect("shader")
        shader = str(ts.next())
        expect("numverts")
        nv = int(ts.next())
        st = np.zeros((nv, 2), np.float32)
        first = np.zeros(nv, np.int64)
        count = np.zeros(nv, np.int64)
        for i in range(nv):
            expect("vert")
            ts.next()
            st[i] = vec(2)
            first[i] = int(ts.next())
            count[i] = int(ts.next())
            if count[i] <= 0:
                raise ValueError("vertex without joint weights")
        expect("numtris")
        nt = int(ts.next())
        tris = np.zeros((nt, 3), np.uint32)
        for i in range(nt):
            expect("tri")
            ts.next()
            tris[i] = [int(ts.next()) for _ in range(3)]
        expect("numweights")
        nw = int(ts.next())
        wj = np.zeros(nw, np.int64)
        wb = np.zeros(nw, np.float32)
        wp = np.zeros((nw, 3), np.float32)
        for i in range(nw):
            expect("weight")
            ts.next()
            wj[i] = int(ts.next())
            if not 0 <= wj[i] < num_joints:
                raise ValueError("joint index out of range")
            wb[i] = _f(ts.next())
            wp[i] = vec(3)
        expect("}")
        order = np.concatenate([np.arange(first[i], first[i] + count[i]) for i in range(nv)]) if nv else \
            np.zeros(0, np.int64)
        scaled = np.zeros((len(order), 4), np.float32)
        scaled[:, :3] = wp[order] * wb[order, None]       # float32 products, as in the engine
        scaled[:, 3] = wb[order]
        meshes.append(Mesh(shader, st, count.astype(np.uint16), tris, scaled, wj[order].astype(np.uint16)))
    return MD5Mesh(joints, meshes)


def _str(s: str) -> bytes:
    b = s.encode("latin-1")
    return struct.pack("<H", len(b)) + b


def bind_bounds(m: MD5Mesh) -> np.ndarray:
    """Bounds of all vertices in the bind pose, as idMD5Mesh::CalcBounds."""
    mats = np.zeros((len(m.joints), 3, 4))
    for i, (_, _, t, q) in enumerate(m.joints):
        x, y, z = q
        w = abs(1.0 - (x * x + y * y + z * z)) ** 0.5
        # idQuat::ToMat3, transposed by idJointMat::SetRotation
        mats[i, :, :3] = np.array([
            [1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
            [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
            [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]).T
        mats[i, :, 3] = t
    lo, hi = np.full(3, np.inf), np.full(3, -np.inf)
    for me in m.meshes:
        if not len(me.st):
            continue
        part = np.einsum("nij,nj->ni", mats[me.joint], me.scaled.astype(np.float64))
        start = np.concatenate([[0], np.cumsum(me.per_vertex.astype(np.int64))[:-1]])
        verts = np.add.reduceat(part, start, axis=0)
        lo, hi = np.minimum(lo, verts.min(0)), np.maximum(hi, verts.max(0))
    if not np.isfinite(lo).all():
        lo = hi = np.zeros(3)
    return np.array([lo, hi])


def write_dmb(m: MD5Mesh) -> bytes:
    out = [b"DMB1", struct.pack("<III", DMB_VERSION, len(m.joints), len(m.meshes)),
           bind_bounds(m).astype("<f4").tobytes()]
    for name, parent, t, q in m.joints:
        out.append(_str(name))
        out.append(struct.pack("<i6f", parent, *t, *q))
    size = sum(len(x) for x in out)
    for me in m.meshes:
        part = [_str(me.shader), struct.pack("<I", len(me.st)), me.st.astype("<f4").tobytes(),
                me.per_vertex.astype("<u2").tobytes(), struct.pack("<I", len(me.tris)),
                me.tris.astype("<u4").tobytes(), struct.pack("<I", len(me.scaled)),
                me.scaled.astype("<f4").tobytes(), me.joint.astype("<u2").tobytes()]
        blob = b"".join(part)
        size += len(blob)
        out.append(blob)
        pad = (-size) % 4
        out.append(b"\0" * pad)
        size += pad
    return b"".join(out)
