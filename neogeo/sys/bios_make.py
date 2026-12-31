"""bios.S as numbers for the C compiler: python3 bios_make.py FROM.bin TO.h"""
import sys
d = open(sys.argv[1], "rb").read(); d += b"\0" * (len(d) & 1)
w = [d[i] << 8 | d[i + 1] for i in range(0, len(d), 2)]
with open(sys.argv[2], "w") as f:
    f.write("/* made from bios.S by bios_make.py */\n")
    for i in range(0, len(w), 16):
        f.write(",".join("0x%x" % x for x in w[i:i + 16]) + ",\n")
