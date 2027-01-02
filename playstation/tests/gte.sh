#!/bin/bash
# gte.sh DIR [SECONDS]: builds and runs gte.c in Flycast (LAB and FLYCAST as for run.sh); fails if values as in games differ
set -e
here=$(cd "$(dirname "$0")" && pwd) core=$here/../../engine/bloom/pcsx out=$1; mkdir -p "$out"
f="-O2 -w -fno-strict-aliasing -DLIGHTREC -DNO_SOCKET -I$core/include -I$core/libpcsxcore -I$core"
kos-cc $f -c "$core/libpcsxcore/gte_sh4.S" -o "$out/gte_sh4.o"
for n in gte gte_nf gte_divider; do
	kos-cc $f -c "$core/libpcsxcore/$n.c" -o "$out/$n.o"
	kos-cc $f -DGTE_PLAIN -c "$core/libpcsxcore/$n.c" -o "$out/ref_$n.o"
	sh-elf-nm "$out/ref_$n.o" | awk '$2 ~ /[TDRB]/ {print $3}' >> "$out/names"
done
sort -u "$out/names" | sed 's/^_\?\(.*\)$/& ref_\1/' | awk '{s=$1; u=(s ~ /^_/) ? "_" : ""; sub(/^_/, "", s); print $1, u "ref_" s}' > "$out/map"
for n in gte gte_nf gte_divider; do sh-elf-objcopy --redefine-syms="$out/map" "$out/ref_$n.o"; done
kos-cc $f "$here/gte.c" "$out"/{gte_sh4,gte,gte_nf,gte_divider,ref_gte,ref_gte_nf,ref_gte_divider}.o -o "$out/gte.elf"
rm "$out/names"
"$here/run.sh" "$out/gte.elf" "$out/run" "${2:-120}" 1
strings "$out/run/log.txt" | grep "GTE\|^  "; strings "$out/run/log.txt" | grep "GTE done" > /dev/null && ! grep -q "(!)" "$out/run/log.txt"   # wild values may differ, see gte.c
