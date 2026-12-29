#!/usr/bin/env bash
# Makes the disc: dist/qrxos/disc.gdi (for emulators and GDEMU).
# usage: make-disc.sh KERNEL.elf TREE OUTDIR [STARTUP]      TREE: what becomes SYS:
set -euo pipefail
elf=$1 tree=$2 out=$3 start=${4:-}
: "${KOS_BASE:?source environ.sh of KallistiOS first}"
mkdir -p "$out"; out=$(cd "$out" && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
cp -r "$tree" "$work/iso"
[ -z "$start" ] || cp "$start" "$work/iso/Startup"
sh-elf-objcopy -O binary -R .stack "$elf" "$work/iso/1ST_READ.BIN"
"$KOS_BASE/utils/makeip/makeip" -f -g "QRX OS ONE" -c "HOMEBREW" "$work/IP.BIN" >/dev/null
mkdir -p "$work/low"; echo "QRX OS One for Dreamcast" > "$work/low/readme.txt"
genisoimage -quiet -input-charset utf-8 -V QRXLOW -J -r -o "$out/track01.iso" "$work/low"
truncate -s %2048 "$out/track01.iso"
low=$(( $(stat -c %s "$out/track01.iso") / 2048 )); [ $low -ge 600 ] || { truncate -s $((600 * 2048)) "$out/track01.iso"; low=600; }
head -c $((2352 * 675)) /dev/zero > "$out/track02.raw"
genisoimage -quiet -input-charset utf-8 -V QRXOSONE -G "$work/IP.BIN" -C 0,45000 -J -r -l -o "$out/track03.iso" "$work/iso"
truncate -s %2048 "$out/track03.iso"
printf '3\n1 0 4 2048 track01.iso 0\n2 %d 0 2352 track02.raw 0\n3 45000 4 2048 track03.iso 0\n' "$low" > "$out/disc.gdi"
du -h "$out/track03.iso"
