#!/bin/sh
# card.sh ELF FOLDER: the memory card on a VMU, the Dreamcast is switched off between two starts. ELF is built with STATS=1; needs mipsel-linux-gnu-gcc.
set -e; here=$(dirname "$(readlink -f "$0")"); w=$2; mkdir -p "$w"
mipsel-linux-gnu-gcc -march=r3000 -mabi=32 -mfp32 -msoft-float -mno-abicalls -fno-pic -G0 -O1 -nostdlib -ffreestanding -static -Wl,-Ttext=0x80010000,--build-id=none,-e,start -T "$here/swap.ld" "$here/card.c" -o "$w/card.elf"
mipsel-linux-gnu-objcopy -O binary "$w/card.elf" "$w/card.bin"
python3 - "$w" <<'P'
import struct, sys
b = open(sys.argv[1] + "/card.bin", "rb").read(); b += bytes(-len(b) % 2048)
head = b"PS-X EXE" + bytes(8) + struct.pack("<12I", 0x80010000, 0, 0x80010000, len(b), 0, 0, 0, 0, 0x801FFF00, 0, 0, 0)
open(sys.argv[1] + "/CARD.EXE", "wb").write(head.ljust(2048, b"\0") + b)
P
python3 "$here/mk.py" "$1" "$w/image" "$w/CARD.EXE" "" > /dev/null
for n in 1 2 3; do KEEP="$w/console" "$here/run.sh" "$w/image/disc.gdi" "$w/out$n" 40 "${3:-600}"; echo "start $n:"; grep -a "^PS says\|PS card" "$w/out$n/log.txt"; done
