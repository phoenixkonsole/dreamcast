import struct

from d3dc import aas

SAMPLE = b'''DewmAAS "1.07"

1234

settings
{
	bboxes
	{
		(-24 -24 0)-(24 24 82)
	}
	usePatches = 0
}
planes 2 {
	0 ( 1 0 0 0 )
	1 ( -1 0 0 0 )
}
vertices 3 {
	0 ( 0 0 0 )
	1 ( 10 0 0 )
	2 ( 0 10 0 )
}
edges 2 {
	0 ( 0 0 )
	1 ( 1 2 )
}
edgeIndex 1 {
	0 ( -1 )
}
faces 2 {
	0 ( 0 0 0 0 0 0 )
	1 ( 0 1 1 2 0 1 )
}
faceIndex 2 {
	0 ( 1 )
	1 ( -1 )
}
areas 3 {
	0 ( 0 0 0 0 0 0 ) 0 {
	}
	1 ( 193 0 0 1 1 0 ) 2 {
		2 2 (1 2 3) (1 2 3.5) 0 1
		4096 2 (1 2 3) (4 5 6) 0 7 {
			"name" "elevator_1"
		}
	}
	2 ( 130 0 1 1 1 1 ) 1 {
		2 1 (4 5 6) (4 5 6.5) 0 1
	}
}
nodes 2 {
	0 ( 0 0 0 )
	1 ( 0 -1 -2 )
}
portals 1 {
	0 ( 0 0 0 0 0 )
}
portalIndex 1 {
	0 ( 0 )
}
clusters 2 {
	0 ( 0 0 0 0 )
	1 ( 2 2 0 0 )
}
'''


def test_parse_counts_and_special():
    a = aas.parse_aas(SAMPLE)
    assert a.crc == 1234
    assert a.settings.startswith(b"{") and a.settings.endswith(b"}")
    assert len(a.planes) == 2 and len(a.vertices) == 3 and a.edge_index == [-1]
    assert a.face_index == [1, -1]
    assert len(a.areas) == 3 and aas.num_reach(a) == 3
    special = a.reach[1][1]
    assert special.travel_type == aas.TFL_SPECIAL and special.special == [(b"name", b"elevator_1")]
    assert a.nodes[1] == (0, -1, -2) and a.clusters[1] == (2, 2, 0, 0)


def test_write_dcb_layout():
    a = aas.parse_aas(SAMPLE)
    d = aas.write_dcb(a)
    assert d[:4] == b"DAS1"
    version, crc, n = struct.unpack_from("<III", d, 4)
    assert (version, crc) == (aas.DAS_VERSION, 1234)
    assert d[16:16 + n] == a.settings
    assert struct.unpack_from("<I", d, 16 + n)[0] == 2        # planes


def test_prune_nothing():
    a = aas.parse_aas(SAMPLE)
    b = aas.prune(a, [True, True, True])
    assert aas.num_reach(b) == 3
    assert b.nodes == a.nodes and b.planes == a.planes
    assert [x[3] for x in b.areas] == [x[3] for x in a.areas]
    first, num = b.areas[2][2:4]
    face = b.faces[abs(b.face_index[first])]
    assert num == 1 and face[:4] == a.faces[1][:4]
    assert b.edge_index[face[4]] == -1
    assert [b.vertices[v] for v in b.edges[1]] == [a.vertices[v] for v in a.edges[1]]


def test_prune_outside():
    a = aas.parse_aas(SAMPLE)
    b = aas.prune(a, [True, True, False])
    assert aas.num_reach(b) == 0           # all reachabilities touch area 2
    assert aas.num_reach(a) == 3           # original unchanged
    assert len(b.areas) == 3 and b.areas[2][3] == 0
    assert b.nodes[1] == (0, -1, 0)        # solid where area 2 was
    assert len(b.faces) == 2               # shared with area 1
    empty = aas.prune(a, [False] * 3)
    assert len(empty.faces) == 1 and empty.nodes[1][1:] == (0, 0) and len(empty.areas) == 3
    aas.write_dcb(empty)


def test_assign():
    a = aas.parse_aas(SAMPLE)
    assert aas.assign(a, [-1, 5, -1]) == [-2, 5, 5]
    a.reach = [[], [], []]
    assert aas.assign(a, [-1, 5, -1]) == [-2, 5, -2]


def test_area_bytes():
    a = aas.parse_aas(SAMPLE)
    c = aas.area_bytes(a)
    assert len(c) == 3 and min(c) > 0
    assert c[1] > c[0]                      # faces and reachabilities cost more than an empty area
    assert aas.area_bytes(aas.empty(a)) == [c[0]]


def test_empty():
    a = aas.parse_aas(SAMPLE)
    b = aas.empty(a)
    assert len(b.areas) == len(b.reach) == len(b.clusters) == 1
    assert len(b.nodes) == 2 and b.nodes[1][1:] == (0, 0)
    assert len(aas.write_dcb(b)) < len(aas.write_dcb(a))


def test_garbage_in_the_unused_face():
    """some compilers leave anything in face 0, the planes of all others moved"""
    a = aas.parse_aas(SAMPLE)
    a.faces[0] = (49512, 13023, 0, 0, 15, 719287184)
    b = aas.prune(a, [True, True, True])
    assert b.planes == a.planes and b.nodes[1][0] == a.nodes[1][0]
    assert max(f[0] for f in b.faces) < len(b.planes)
