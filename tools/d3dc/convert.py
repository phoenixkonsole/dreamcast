#!/usr/bin/env python3
"""The command line of d3dc/convert.py. The image creator takes that one: other
games have a convert.py as well."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from d3dc.convert import main  # noqa: E402

if __name__ == "__main__":
    main()
