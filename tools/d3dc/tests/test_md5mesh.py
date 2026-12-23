import struct

import numpy as np

from d3dc import md5mesh

SAMPLE = b'''MD5Version 10
commandline ""
numJoints 2
numMeshes 1
joints {
	"origin"	-1 ( 0 0 0 ) ( 0 0 0 )
	"arm"	0 ( 1 2 3 ) ( 0.5 0 0 )
}
mesh {
	shader "models/test"
	numverts 3
	vert 0 ( 0 0 ) 0 1
	vert 1 ( 1 0 ) 1 2
	vert 2 ( 0 1 ) 3 1
	numtris 1
	tri 0 0 1 2
	numweights 4
	weight 0 0 1 ( 1 0 0 )
	weight 1 0 0.25 ( 0 4 0 )
	weight 2 1 0.75 ( 0 0 8 )
	weight 3 1 1 ( 2 2 2 )
}
'''


def test_parse_scales_weights_in_vertex_order():
    m = md5mesh.parse_md5mesh(SAMPLE)
    assert [j[0] for j in m.joints] == ["origin", "arm"]
    me = m.meshes[0]
    assert me.shader == "models/test"
    assert list(me.per_vertex) == [1, 2, 1]
    assert list(me.joint) == [0, 0, 1, 1]
    np.testing.assert_allclose(me.scaled[1], [0, 1, 0, 0.25])
    np.testing.assert_allclose(me.scaled[2], [0, 0, 6, 0.75])


def test_write_layout():
    data = md5mesh.write_dmb(md5mesh.parse_md5mesh(SAMPLE))
    assert data[:4] == b"DMB1"
    assert struct.unpack_from("<III", data, 4) == (md5mesh.DMB_VERSION, 2, 1)
    assert len(data) % 4 == 0


def test_bind_bounds():
    m = md5mesh.parse_md5mesh(SAMPLE.replace(b"( 0.5 0 0 )", b"( 0 0 0 )"))
    # vertices: (1 0 0), 0.25*(0 4 0) + 0.75*((1 2 3) + (0 0 8)), (3 4 5)
    np.testing.assert_allclose(md5mesh.bind_bounds(m), [[0.75, 0, 0], [3, 4, 8.25]])
    # 90 degrees about x: (0 4 0) turns to (0 0 4) or (0 0 -4), lengths stay
    m = md5mesh.parse_md5mesh(SAMPLE)
    assert np.isfinite(md5mesh.bind_bounds(m)).all()
