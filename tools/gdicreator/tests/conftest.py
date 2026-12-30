"""Most tests read the files of a GDI: small images without filling and error
correction are enough for that. test_gdi.py looks at the real ones."""
import os

os.environ["DC_COMPACT_GDI"] = "1"
