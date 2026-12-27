"""Pictures for the PowerVR2 and rows of triangles: the code of Redline Atlas. (c) 2026 Pascal Papara, GPL v3."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../redline/tools"))
from rdata.pack import _mesh as mesh_bytes, _morton, _words, encode, strips  # noqa: E402, F401
