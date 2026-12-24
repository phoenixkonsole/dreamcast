"""Engine overlay: .proc skeleton and entity-only .map (synthetic data)."""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from d3dc import engine_maps  # noqa: E402

PROC = b'''mapProcFile003
// comment
model { /* name = */ "_area0" /* numSurfaces = */ 1
/* surface 0 */ { "textures/a" /* numVerts = */ 3 /* numIndexes = */ 3
( 0 0 0 0 0 0 0 1 ) ( 1 0 0 1 0 0 0 1 ) ( 0 1 0 0 1 0 0 1 )
0 1 2 }
}
model { "func_static_1" 0 }
shadowModel { "_prelight_x" 3 3 0 0 ( 0 0 0 ) ( 1 0 0 ) ( 0 1 0 ) 0 1 2 }
interAreaPortals { 2 1
/* iap 0 */ 4 0 1 ( 0 0 0 ) ( 0 1 0 ) ( 0 1 1 ) ( 0 0 1 )
}
nodes { 1
/* node 0 */ ( 1 0 0 0 ) -1 -2
}
'''

MAP = b'''Version 2
// entity 0
{
"classname" "worldspawn"
"call" "map_x::main"
// primitive 0
{
 brushDef3
 {
  ( 0 0 1 -64 ) ( ( 0.03125 0 0 ) ( 0 0.03125 0 ) ) "textures/a" 0 0 0
 }
}
}
// entity 1
{
"classname" "info_player_start"
"gui_parm1" "http://example//x"
"origin" "0 0 0"
}
'''


class EngineMapsTest(unittest.TestCase):
    def test_proc_skeleton(self):
        out, st = engine_maps.strip_proc(PROC)
        self.assertTrue(out.startswith(b"mapProcFile003"))
        self.assertRegex(out, rb'model { "_area0" -1 \( \S+ \S+ \S+ \S+ \S+ \S+ \) }')
        self.assertIn(b'model { "func_static_1" 0 }', out)
        self.assertNotIn(b"shadowModel", out)
        self.assertNotIn(b"textures/a", out)
        self.assertIn(b"interAreaPortals { 2 1", out)
        self.assertIn(b"nodes { 1", out)
        self.assertEqual(st, {"models": 2, "surfaces_dropped": 1, "shadow_models_dropped": 1})

    def test_nodes_that_only_find_the_solid_go(self):
        # 0: area 0 | 1;  1: solid | 2;  2: area 1 | 3;  3: solid | area 1;  1 to 3 are area 1
        keep, children = engine_maps.merge_nodes([(-1, 1), (0, 2), (-2, 3), (0, -2)])
        self.assertEqual((keep, children), ([0], [(-1, -2)]))
        # one with both areas below it stays, its number changes
        keep, children = engine_maps.merge_nodes([(1, 2), (0, -1), (-1, 3), (-2, 0)])
        self.assertEqual((keep, children), ([0, 2], [(-1, 1), (-1, -2)]))
        # the first node stays in any case
        self.assertEqual(engine_maps.merge_nodes([(0, 1), (-1, 0)]), ([0], [(0, -1)]))

    def test_fracture_model_keeps_surfaces(self):
        mp = (b'Version 2\n{\n"classname" "worldspawn"\n{\nbrushDef3\n{\n}\n}\n}\n'
              b'{\n"classname" "func_fracture"\n"name" "_area0"\n{\nbrushDef3\n{\n}\n}\n}\n')
        keep = engine_maps.surface_models(mp)
        self.assertEqual(keep, {b"_area0"})
        out, st = engine_maps.strip_proc(PROC, keep)
        self.assertNotIn(b'model { "_area0" -1', out)
        self.assertIn(b'"textures/a"', out)
        self.assertEqual(st, {"models": 2, "surfaces_dropped": 0, "shadow_models_dropped": 1})

    def test_cm_crc(self):
        self.assertEqual(engine_maps.cm_geometry_crc(b'CM "1.00"\n\n3487349886\n\ncollisionModel'), 3487349886)

    def test_map_entities_only(self):
        out, st = engine_maps.strip_map(MAP, 1234)
        self.assertNotIn(b"brushDef3", out)
        self.assertIn(b'"dc_geometryCRC" "1234"', out)
        self.assertIn(b'"call" "map_x::main"', out)
        # "//" inside a value is not a comment
        self.assertIn(b'"gui_parm1" "http://example//x"', out)
        self.assertEqual(st, {"entities": 2, "primitives_dropped": 1})
        self.assertTrue(out.startswith(b"Version 2\n"))


if __name__ == "__main__":
    unittest.main()
