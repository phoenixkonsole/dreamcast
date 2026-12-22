import struct

import numpy as np

from d3dc import anims

SAMPLE = b'''MD5Version 10
commandline ""

numFrames 3
numJoints 2
frameRate 24
numAnimatedComponents 4

hierarchy {
	"origin"	-1 1 0	//
	"Head"	0 56 1	// origin ( Qx Qy Qz )
}

bounds {
	( -10.5 -2 0 ) ( 10.25 2 70 )
	( -11 -2 0 ) ( 11 2 70 )
	( -12 -2 0 ) ( 12 2 70 )
}

baseframe {
	( 5 0 0 ) ( 0 0 0 )
	( 0 0 60 ) ( 0.1 0.2 0.3 )
}

frame 0 {
	 5 0.1 0.2 0.3
}

frame 1 {
	 15 0.1 0.25 0.3
}

frame 2 {
	 25 -0.1 0.2 0.35
}
'''


def test_parse():
    a = anims.parse_md5anim(SAMPLE)
    assert a.num_frames == 3 and a.frame_rate == 24
    assert a.joints == [(b"origin", -1, 1, 0), (b"Head", 0, 56, 1)]
    assert a.frames.shape == (3, 4) and a.frames[2, 0] == 25


def test_prepare_like_the_engine():
    a = anims.parse_md5anim(SAMPLE)
    frames, base, delta = anims.prepare(a)
    # root x relative to the base frame, total delta from the last frame
    assert list(frames[:, 0]) == [0, 10, 20]
    assert list(delta) == [20, 0, 0]
    assert list(base[0, 4:]) == [0, 0, 0]                   # root translation zeroed
    assert abs(base[1, 3] - np.sqrt(1 - 0.14)) < 1e-6       # w from x y z


def test_quantize_error():
    a = anims.parse_md5anim(SAMPLE)
    frames, _, _ = anims.prepare(a)
    mn, scale, q = anims.quantize(frames)
    back = anims.dequantize(mn, scale, q)
    assert np.abs(back - frames).max() <= (frames.max(0) - frames.min(0)).max() / 65535
    assert anims.max_error(a) < 1e-3


def test_dca_layout():
    a = anims.parse_md5anim(SAMPLE)
    d = anims.write_dca(a)
    assert d[:4] == b"DCA1"
    version, nf, nj, rate, nc = struct.unpack_from("<I4i", d, 4)
    assert (version, nf, nj, rate, nc) == (anims.DCA_VERSION, 3, 2, 24, 4)
    pos = 52
    for name in (b"origin", b"Head"):
        n, = struct.unpack_from("<H", d, pos)
        assert d[pos + 2:pos + 2 + n] == name
        pos += 2 + n + 6
    pos += -pos % 4
    size, = struct.unpack_from("<I", d, pos)
    assert size == nf * 12 + nj * 28 + nc * 8 + nf * nc * 2 == len(d) - pos - 4
    bounds = struct.unpack_from("<6h", d, pos + 4)
    assert bounds == (-11, -2, 0, 11, 2, 70)                # rounded outwards
