#!/bin/sh
# The code of a program and what the recompiler makes of it:  blocks.sh EBOOT.PBP address...      (after make sh4)
# (c) 2026 Pascal Papara. GPL v3 or later.
T=$(cd "$(dirname "$0")/../.." && pwd)/build/psp/jit-sh4; D=$(mktemp -d); E=$(realpath "$1"); shift; cd "$D" || exit 1
qemu-sh4 "$T" -b "$E" "$@"
for a in "$@"; do
	echo "==== $a"; mips-linux-gnu-objdump -D -b binary -m mips:isa32r2 -EL --adjust-vma=0x$a --no-show-raw-insn $a.mips 2>/dev/null | tail -n +8
	echo "----"; sh4-linux-gnu-objdump -D -b binary -m sh4 -EL --no-show-raw-insn $a.sh4 | tail -n +8
done; rm -r "$D"
