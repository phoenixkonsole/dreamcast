#!/usr/bin/env python3
"""See etdata/convert.py."""
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [here, os.path.join(here, "..", "..", "rtcw", "tools")]      # rtcwdata has the textures and sounds

from etdata.convert import main     # noqa: E402

if __name__ == "__main__":
    main()
