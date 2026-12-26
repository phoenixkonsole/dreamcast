#!/usr/bin/env python3
"""Command line of rtcwdata/convert.py. GPL-3.0-or-later."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))     # python3 -I leaves it out
from rtcwdata.convert import main

if __name__ == "__main__":
    main()
