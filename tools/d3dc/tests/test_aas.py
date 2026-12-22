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


def test_keep_reach_only_inside():
    a = aas.parse_aas(SAMPLE)
    b = aas.keep_reach(a, [True, True, False])
    assert aas.num_reach(b) == 0           # all reachabilities touch area 2
    assert aas.num_reach(a) == 3           # original unchanged
    b = aas.keep_reach(a, [True, True, True])
    assert aas.num_reach(b) == 3


def test_dcr_holds_the_reachabilities_only():
    a = aas.parse_aas(SAMPLE)
    d = aas.write_dcr(a)
    assert d[:4] == b"DCR1"
    assert struct.unpack_from("<III", d, 4) == (aas.DAS_VERSION, 1234, 3)
    # the same bytes as in the whole file, without the areas' own numbers
    b = aas.write_dcb(a)
    pos = 16
    for rl in a.reach:
        n = len(aas._reach_bytes(rl))
        assert struct.unpack_from("<I", d, pos)[0] == len(rl)
        assert d[pos:pos + n] in b
        pos += n
    assert pos == len(d)
