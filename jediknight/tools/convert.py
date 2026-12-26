#!/usr/bin/env python3
"""See jkdata/convert.py. GPL-2.0-or-later."""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from jkdata.convert import main  # noqa: E402
if __name__ == "__main__":
    main()
