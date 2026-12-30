#!/usr/bin/env python3
"""Command line of avpdata/convert.py. (c) 2026 Pascal Papara, MIT licence, see ../LICENSE."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))     # python3 -I leaves it out
from avpdata.convert import main

if __name__ == "__main__":
    sys.exit(main())
