import struct

from d3dc import collision

CM = b'''CM "1.00"

1234

collisionModel "worldMap" {
	vertices { /* numVertices = */ 4
	/* 0 */ ( 0 0 0 )
	/* 1 */ ( 64 0 0 )
	/* 2 */ ( 64 64 0 )
	/* 3 */ ( 0 64 0 )
	}
	edges { /* numEdges = */ 5
	/* 0 */ ( 0 0 ) 0 0
	/* 1 */ ( 0 1 ) 0 1
	/* 2 */ ( 1 2 ) 0 1
	/* 3 */ ( 2 3 ) 1 2
	/* 4 */ ( 3 0 ) 0 1
	}
	nodes {
	( 0 32 )
	( -1 0 )
	( -1 0 )
	}
	polygons /* polygonMemory = */ 72 {
	4 ( 1 2 3 4 ) ( 0 0 1 ) 0 ( 0 0 0 ) ( 64 64 0 ) "textures/base_floor/a"
	3 ( -3 2 1 ) ( 0 0 -1 ) 0 ( 0 0 0 ) ( 64 64 0 ) "textures/base_floor/b"
	}
	brushes /* brushMemory = */ 140 {
	2 {
	( 0 0 1 ) 8
	( 0 0 -1 ) 0
	} ( 0 0 0 ) ( 64 64 8 ) "solid,opaque"
	1 {
	( 1 0 0 ) 4
	} ( 0 0 0 ) ( 4 4 4 ) 1
	}
}
collisionModel "*1" {
	vertices { /* numVertices = */ 0
	}
	edges { /* numEdges = */ 0
	}
	nodes {
	( -1 0 )
	}
	polygons {
	}
	brushes {
	}
}
'''


def test_parse():
    cf = collision.parse_cm(CM)
    assert cf.crc == 1234
    w, m = cf.models
    assert w.name == b"worldMap" and m.name == b"*1"
    assert len(w.vertices) == 4 and w.edges[3] == (2, 3, 1, 2)
    assert w.nodes == [(0, 32.0), (-1, 0.0), (-1, 0.0)]
    assert w.polygon_memory == 72 and m.polygon_memory == -1
    assert w.polygons[1].edges == [-3, 2, 1]
    assert w.polygons[0].material == b"textures/base_floor/a"
    assert w.brushes[0].contents == b"solid,opaque" and w.brushes[1].contents == 1
    assert w.brushes[0].planes[1] == (0.0, 0.0, -1.0, 0.0)


def test_write_layout():
    out = collision.write_dcm(collision.parse_cm(CM))
    assert out[:4] == b"DCM1"
    assert struct.unpack_from("<II", out, 4) == (collision.DCM_VERSION, 1234)
    n = struct.unpack_from("<I", out, 12)[0]
    pos, strings = 16, []
    for _ in range(n):
        ln = struct.unpack_from("<H", out, pos)[0]
        strings.append(out[pos + 2:pos + 2 + ln])
        pos += 2 + ln
    assert strings[0] == b"worldMap" and b"solid,opaque" in strings
    assert struct.unpack_from("<I", out, pos)[0] == 2      # models
    assert struct.unpack_from("<HI", out, pos + 4) == (0, 4)  # name, vertices


def test_subset_renumbers_edges_and_vertices():
    w = collision.parse_cm(CM).models[0]
    sub = collision.subset_model(w, [1], [0])
    # polygon 1 uses edges 3, 2, 1 -> new 1, 2, 3; sign kept
    assert sub.polygons[0].edges == [-1, 2, 3]
    assert sub.edges[0] == w.edges[0]
    assert len(sub.edges) == 4 and len(sub.vertices) == 4
    v0, v1 = sub.edges[1][:2]
    assert (sub.vertices[v0], sub.vertices[v1]) == (w.vertices[2], w.vertices[3])
    assert sub.brushes == [w.brushes[0]]
    assert sub.nodes == w.nodes
    assert sub.polygon_memory == 60 + 2 * 4


def test_player_start():
    m = b'{\n"classname" "worldspawn"\n{ brushDef3 { } }\n}\n{\n"classname" "info_player_start"\n"origin" "1 -2 3.5"\n}\n'
    assert collision.player_start(m) == (1.0, -2.0, 3.5)
    assert collision.player_start(b"{}") is None


def test_prune_nodes_drops_empty_children():
    # root splits x at 0: children[0] is x >= 0, children[1] is x <= 0;
    # children[0] splits y at 0 again
    nodes = [(0, 0.0), (1, 0.0), (-1, 0.0), (-1, 0.0), (-1, 0.0)]
    # one item at x 10..20, y 5..6: only the root's front, then y front
    pruned = collision.prune_nodes(nodes, [(10, 5, 0, 20, 6, 1)], 0)
    assert pruned == [(-1, 0.0)]
    # an item on each side of the root keeps the root, the front's y split
    # collapses into its only used child
    pruned = collision.prune_nodes(nodes, [(10, 5, 0, 20, 6, 1), (-20, 0, 0, -10, 1, 1)], 0)
    assert pruned == [(0, 0.0), (-1, 0.0), (-1, 0.0)]
    # items on both sides of the y split keep the whole tree
    items = [(10, 5, 0, 20, 6, 1), (10, -6, 0, 20, -5, 1), (-20, 0, 0, -10, 1, 1)]
    assert collision.prune_nodes(nodes, items, 0) == nodes
    assert collision.prune_nodes(nodes, items) == [(-1, 0.0)]     # few items: one leaf
