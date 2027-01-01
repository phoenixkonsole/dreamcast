"""Names and sizes of the arguments of the kernel's functions, from the list of exports in nxdk (public domain, CC0):
    python3 xbox/tools/kernel_names.py nxdk/lib/xboxkrnl/xboxkrnl.exe.def > xbox/sys/krnl_names.h
"""
import re
import sys
print("/* made by tools/kernel_names.py: bytes of arguments on the stack, registers used for arguments, name. 255: data */")
known = {}
for line in open(sys.argv[1]):
    m = re.match(r"\s+(@?)(\w+?)(?:@(\d+))?\s+@\s+(\d+)\s+NONAME(\s+DATA)?", line)
    if m:
        size = int(m[3] or 0); regs = min(size // 4, 2) if m[1] else 0
        known[int(m[4])] = (255 if m[5] else size - regs * 4, regs, m[2])
for n in range(max(known) + 1):
    s, r, name = known.get(n, (0, 0, "?"))
    print('{%d,%d,"%s"},' % (s, r, name))
