# Three errors of the generated interpreter C68K: the last bit that asl Dx,Dy shifts out when the number is as big as the
# register, and the one of roxr.l Dx,Dy. And roxl.l and roxr.l by 32: C does not say what a shift by all the bits of a number is
import re, sys
s = open(sys.argv[1]).read()
parts, n, m, k = re.split(r"(?=^OP_0x)", s, flags=re.M), 0, 0, 0
for i, p in enumerate(parts):
    op = int(p[5:9], 16) if p.startswith("OP_0x") else 0
    if op & 0xF138 == 0xE120:                    # asl by a register
        bits = 8 << (op >> 6 & 3)
        q = re.sub(r"if \(sft == \d+\)", "if (sft == %d)" % bits, p)
        n += q != p
        parts[i] = q
    elif op & 0xF1F8 == 0xE0B0:
        q = p.replace("((u32)src >> (32 - sft)) << C68K_SR_X_SFT", "((u32)src >> (sft - 1)) << C68K_SR_X_SFT")
        m += q != p
        parts[i] = q
    if op & 0xF0F8 == 0xE0B0:
        shift = "((u32)src %s sft)" % ("<<" if op & 0x100 else ">>")
        k += shift in parts[i]
        parts[i] = parts[i].replace(shift, shift.replace("sft", "(sft - 1)")[:-1] + " %s 1)" % shift[10:12])
if not n or not m or k != 2:
    sys.exit("c68kfix.py: the generated file looks different")
open(sys.argv[1], "w").write("".join(parts))
