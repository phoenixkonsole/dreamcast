#!/usr/bin/env bash
# Bootable GD-ROM image of the port with the data of your own copy:
#   tools/sedc/convert.py GAME_FOLDER data && sam/make-disc.sh data out/sam [NAME=VALUE ...]
# NAME=VALUE goes to SAM.INI (SAM_LEVEL, SAM_FRAMES, SAM_PAD, SAM_DEMO_WAIT, see sam/sys).
# Needs the KOS environment and genisoimage. The image holds game data: keep it to yourself.
set -eu
data=${1:?folder from tools/sedc/convert.py}; out=${2:?output folder}; shift 2
elf=${ELF:-$(dirname "$0")/../build/sam/dc/sam.elf}
: "${KOS_BASE:?Source the KOS environ.sh first}"
makeip=$KOS_BASE/utils/makeip/makeip
test -x "$makeip" || make -C "$KOS_BASE/utils/makeip" >/dev/null
mkdir -p "$out"
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/hd" "$work/ld"
sh-elf-objcopy -O binary -R .stack -R .eh_frame "$elf" "$work/hd/1ST_READ.BIN"
cp "$(dirname "$elf")/SAM.EH" "$work/hd/"
for f in "$data"/*; do ln -s "$(realpath "$f")" "$work/hd/"; done
for s in "$@"; do echo "$s"; done > "$work/hd/SAM.INI"
"$makeip" -f -g "SERIOUS SAM DREAMCAST" -c "LOCAL TEST" "$work/IP.BIN" >/dev/null
genisoimage -quiet -f -l -r -D -C 0,45000 -V SAM_DC -G "$work/IP.BIN" -o "$out/track03.iso" "$work/hd"
echo "Serious Sam for the Dreamcast" > "$work/ld/README.TXT"
genisoimage -quiet -l -V SAM_DC -o "$out/track01.iso" "$work/ld"
t1=$(( $(stat -c %s "$out/track01.iso") / 2048 ))
head -c $(( 300 * 2352 )) /dev/zero > "$out/track02.raw"
printf '3\n1 0 4 2048 track01.iso 0\n2 %d 0 2352 track02.raw 0\n3 45000 4 2048 track03.iso 0\n' $(( t1 + 150 )) > "$out/disc.gdi"
