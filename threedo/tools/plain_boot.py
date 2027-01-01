"""Takes the third-party 3DO logo out of the program file of opera-boot, commit f218d9f49ee47c261df8d015ec40c83ca5019766.

    python plain_boot.py opera-boot.bin BOOT.ROM

Our copy of the source (threedo/opera-boot) has the same change: the table of the emblem, its colours and the letters "3DO" are zeros, so
the boot screen only shows the line "Opera Boot" and its date. All sizes and addresses stay as they were. Doing it in the file saves the
compiler of the 3DO DevKit; only the exact file this was written for is accepted.
"""
import hashlib
import sys

BEFORE = "6cbd0664c36e64c315b699b43dfc27c176597ef8f393279f199986fa5b6ba3bb"
PARTS = ((1500, 8), (1508, 351), (1860, 21))           # logo_pal, logo_data, word_rows: where and how many bytes

with open(sys.argv[1], "rb") as f:
    rom = bytearray(f.read())
if hashlib.sha256(rom).hexdigest() != BEFORE:
    sys.exit("This is not the opera-boot file this script knows")
for at, size in PARTS:
    rom[at:at + size] = bytes(size)
with open(sys.argv[2], "wb") as f:
    f.write(rom)
