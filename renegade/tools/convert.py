#!/usr/bin/env python3
"""Command line of rendata/convert.py. (c) 2026 Pascal Papara. GPL v3."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))     # python3 -I leaves it out
from rendata.convert import command

if __name__ == "__main__":
    command()
