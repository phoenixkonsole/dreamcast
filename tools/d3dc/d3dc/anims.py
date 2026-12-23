"""MD5 animations (.md5anim) in the binary form the Dreamcast engine loads
(<file>.md5anim.dca, see Anim_dc.cpp).

Only the header and the joint table stay in memory on the Dreamcast; the
frame data (per-frame bounds, base frame, components) is loaded when the
animation is played, into a cache with a fixed budget. Components are
quantized to 16 bits per component with a per-component range: the error is
at most 1/131070 of the component's range over the animation (0.0008 units
for a 100 unit move, 0.00002 for a quaternion component). Bounds are
rounded outwards to whole units.

<file>.dca layout, little endian:
  "DCA1" u32 version
  i32 numFrames numJoints frameRate numAnimatedComponents
  f32 totalDelta[3], f32 rootRotation[4] (x y z w of the base frame's root)
  per joint: u16 length + name, i16 parent animBits firstComponent
  padding to 4 bytes, u32 dataSize, then the data block:
    i16 bounds[numFrames][6]
    f32 baseFrame[numJoints][7] (q xyzw, t xyz as idJointQuat; root
        translation zero)
    f32 componentMin[numAnimatedComponents], f32 componentScale[...]
    u16 components[numFrames][numAnimatedComponents]
"""
from __future__ import annotations

import re
import struct
from dataclasses import dataclass

import numpy as np

DCA_VERSION = 1
ANIM_TX, ANIM_TY, ANIM_TZ = 1, 2, 4


@dataclass
class MD5Anim:
    frame_rate: int
    joints: list            # (name bytes, parent, animBits, firstComponent)
    bounds: np.ndarray      # (frames, 6) float32
    base: np.ndarray        # (joints, 6) float32: t xyz, compressed q xyz
    frames: np.ndarray      # (frames, components) float32

    @property
    def num_frames(self):
        return len(self.bounds)


def _block(data: bytes, keyword: bytes, start: int = 0):
    i = data.index(keyword, start)
    b = data.index(b"{", i)
    e = data.index(b"}", b)
    return data[b + 1:e], e + 1


def _numbers(text: bytes, count: int) -> np.ndarray:
    v = np.array(text.replace(b"(", b" ").replace(b")", b" ").split(), dtype=np.float32)
    if len(v) != count:
        raise ValueError("expected %d numbers, got %d" % (count, len(v)))
    return v


def _header_int(data: bytes, key: bytes) -> int:
    m = re.search(rb"\b" + key + rb"\s+(-?\d+)", data)
    if not m:
        raise ValueError("no %s" % key.decode())
    return int(m.group(1))


def parse_md5anim(data: bytes) -> MD5Anim:
    if not data.lstrip().startswith(b"MD5Version 10"):
        raise ValueError("not an MD5Version 10 animation")
    nf = _header_int(data, b"numFrames")
    nj = _header_int(data, b"numJoints")
    rate = _header_int(data, b"frameRate")
    nc = _header_int(data, b"numAnimatedComponents")
    text, pos = _block(data, b"hierarchy")
    joints = []
    for line in text.split(b"\n"):
        line = line.split(b"//")[0].strip()
        if not line:
            continue
        m = re.match(rb'"([^"]*)"\s+(-?\d+)\s+(\d+)\s+(\d+)', line)
        joints.append((m.group(1), int(m.group(2)), int(m.group(3)), int(m.group(4))))
    if len(joints) != nj:
        raise ValueError("expected %d joints, got %d" % (nj, len(joints)))
    text, pos = _block(data, b"bounds", pos)
    bounds = _numbers(text, nf * 6).reshape(nf, 6)
    text, pos = _block(data, b"baseframe", pos)
    base = _numbers(text, nj * 6).reshape(nj, 6)
    rest = re.sub(rb"frame\s+\d+\s*\{|\}", b" ", data[pos:])
    frames = _numbers(rest, nf * nc).reshape(nf, nc)
    return MD5Anim(rate, joints, bounds, base, frames)


def _cquat_to_quat(c: np.ndarray) -> np.ndarray:
    """idCQuat::ToQuat: w = sqrt(fabs(1 - (x*x + y*y + z*z)))."""
    c = c.astype(np.float32)
    w = np.sqrt(np.abs(np.float32(1) - (c[:, 0] * c[:, 0] + c[:, 1] * c[:, 1] + c[:, 2] * c[:, 2])))
    return np.concatenate([c, w[:, None]], axis=1).astype(np.float32)


def prepare(a: MD5Anim):
    """What idMD5Anim::LoadAnim computes: root translation relative to the
    base frame, total move delta, base quaternions. Returns
    (frames, base_qt[joints,7] as idJointQuat: q xyzw then t xyz, total_delta[3])."""
    frames = a.frames.copy()
    base_t = a.base[:, :3].copy()
    delta = np.zeros(3, np.float32)
    if frames.shape[1]:
        _, _, bits, first = a.joints[0]
        c = first
        for axis, bit in enumerate((ANIM_TX, ANIM_TY, ANIM_TZ)):
            if bits & bit:
                frames[:, c] -= base_t[0, axis]
                delta[axis] = frames[-1, c]
                c += 1
    base_t[0] = 0
    base_qt = np.concatenate([_cquat_to_quat(a.base[:, 3:]), base_t], axis=1).astype(np.float32)
    return frames, base_qt, delta


def quantize(frames: np.ndarray):
    """Per component: min, scale and u16 values; value = min + q * scale."""
    mn = frames.min(axis=0) if len(frames) else np.zeros(frames.shape[1], np.float32)
    mx = frames.max(axis=0) if len(frames) else mn
    scale = ((mx.astype(np.float64) - mn) / 65535.0).astype(np.float32)
    safe = np.where(scale > 0, scale, 1).astype(np.float64)
    q = np.rint((frames.astype(np.float64) - mn) / safe)
    q = np.clip(np.where(scale > 0, q, 0), 0, 65535).astype(np.uint16)
    return mn.astype(np.float32), scale, q


def dequantize(mn, scale, q):
    return (mn + q.astype(np.float32) * scale).astype(np.float32)


def write_dca(a: MD5Anim) -> bytes:
    frames, base_qt, delta = prepare(a)
    mn, scale, q = quantize(frames)
    nf, nc = frames.shape
    out = [b"DCA1", struct.pack("<I4i", DCA_VERSION, nf, len(a.joints), a.frame_rate, nc),
           struct.pack("<3f", *delta), struct.pack("<4f", *base_qt[0, :4])]
    for name, parent, bits, first in a.joints:
        out.append(struct.pack("<H", len(name)) + name + struct.pack("<3h", parent, bits, first))
    head = b"".join(out)
    head += b"\0" * (-len(head) % 4)
    b = a.bounds
    bq = np.concatenate([np.floor(b[:, :3]), np.ceil(b[:, 3:])], axis=1)
    bq = np.clip(bq, -32768, 32767).astype("<i2")
    block = b"".join([bq.tobytes(), base_qt.astype("<f4").tobytes(), mn.astype("<f4").tobytes(),
                      scale.astype("<f4").tobytes(), q.astype("<u2").tobytes()])
    return head + struct.pack("<I", len(block)) + block


def max_error(a: MD5Anim) -> float:
    frames, _, _ = prepare(a)
    mn, scale, q = quantize(frames)
    if not frames.size:
        return 0.0
    return float(np.abs(dequantize(mn, scale, q) - frames).max())
