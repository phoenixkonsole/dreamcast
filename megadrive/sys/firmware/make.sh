#!/bin/sh
# makes ../firmware.h again: needs m68k-linux-gnu-as (binutils)
set -e; cd "$(dirname "$0")"; t=$(mktemp -d)
echo "/* made by firmware/make.sh */" > ../firmware.h
for n in main sub; do
	m68k-linux-gnu-as -m68000 -o $t/$n.o $n.S; m68k-linux-gnu-ld -Ttext=0 -e 0 -o $t/$n.elf $t/$n.o; m68k-linux-gnu-objcopy -O binary -j .text $t/$n.elf $t/$n.bin
	python3 -I - $t/$n.bin $n >> ../firmware.h <<'P'
import sys
d = open(sys.argv[1], "rb").read(); d += b"\0" * (len(d) % 2); w = [int.from_bytes(d[i:i + 2], "big") for i in range(0, len(d), 2)]
print("/* runs of equal words are written as a count and the word */\nstatic const unsigned short firmware_%s[] = {" % sys.argv[2])
out, i = [], 0
while i < len(w):
    n = 1
    while i + n < len(w) and w[i + n] == w[i]: n += 1
    if n > 3: out += [0, n, w[i]]; i += n
    else:
        k = i
        while k < len(w) and k - i < 9999 and not (k + 3 < len(w) and w[k] == w[k + 1] == w[k + 2] == w[k + 3]): k += 1
        out += [k - i] + w[i:k]; i = k
print("\t" + ",".join("0x%X" % x for x in out) + " };")
P
done
rm -r $t
