"""Pictures for the PowerVR2 and rows of triangles: the code of Redline Atlas. (c) 2026 Pascal Papara, GPL v3."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../redline/tools"))
from rdata import menus  # noqa: E402, F401
from rdata.pack import _mesh as mesh_bytes, _morton, _words, encode, pack_sound, strips  # noqa: E402, F401
from rdata.sound import FONT, adpcm  # noqa: E402, F401
