#!/bin/sh
# swap.sh ELF FOLDER: two discs on one image and the change between them. ELF is built with STATS=1; needs mipsel-linux-gnu-gcc.
set -e; here=$(dirname "$(readlink -f "$0")"); w=$2; mkdir -p "$w/discs"
mipsel-linux-gnu-gcc -march=r3000 -mabi=32 -mfp32 -msoft-float -mno-abicalls -fno-pic -G0 -O1 -nostdlib -ffreestanding -static -Wl,-Ttext=0x80010000,--build-id=none,-e,start -T "$here/swap.ld" "$here/swap.c" -o "$w/swap.elf"
mipsel-linux-gnu-objcopy -O binary "$w/swap.elf" "$w/swap.bin"
python3 - "$here" "$w" <<'P'
import struct, sys
sys.path.insert(0, sys.argv[1] + "/../../tools/gdicreator")
from creator import playstation as ps
b = open(sys.argv[2] + "/swap.bin", "rb").read(); b += bytes(-len(b) % 2048)
head = b"PS-X EXE" + bytes(8) + struct.pack("<12I", 0x80010000, 0, 0x80010000, len(b), 0, 0, 0, 0, 0x801FFF00, 0, 0, 0)
for n in "ONE", "TWO":
    d = bytearray(ps.wrap(head.ljust(2048, b"\0") + b)); at = d.index(b"\1CD001"); d[at + 40:at + 72] = ("DISC " + n).ljust(32).encode()
    open(f"{sys.argv[2]}/discs/DISC {n}.iso", "wb").write(d)
P
python3 "$here/mk.py" "$1" "$w/image" "$w/discs" "${3:-240:menu:1 480:menu:1 m:adadadaua}" > /dev/null
"$here/run.sh" "$w/image/disc.gdi" "$w/out" 40 "${4:-1200}"
grep -a "^PS says" "$w/out/log.txt"
