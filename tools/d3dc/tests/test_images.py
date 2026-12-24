"""Texture files with a DX10 header (BC7)."""

import struct

import numpy as np

from d3dc.images import decode_dds


def _bc7(block: bytes, w=4, h=4) -> bytes:
    head = struct.pack("<7I44x", 124, 0x81007, h, w, 16, 0, 1)
    pf = struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0)
    caps = struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    return b"DDS " + head + pf + caps + struct.pack("<5I", 98, 3, 0, 1, 0) + block


def test_bc7():
    # mode 5, both ends the same: 7 bits of red, green and blue twice, 8 of alpha twice
    bits, at = 1 << 5, 8
    for value, width in ((127, 7), (127, 7), (0, 7), (0, 7), (64, 7), (64, 7), (255, 8), (255, 8)):
        bits |= value << at
        at += width
    out = decode_dds(_bc7(bits.to_bytes(16, "little")))
    assert out.shape == (4, 4, 4) and out.dtype == np.float32
    assert (out == out[0, 0]).all()
    assert out[0, 0].tolist() == [255, 0, 129, 255]
