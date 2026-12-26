#!/usr/bin/env bash
# A local disc image (GDI) for Flycast or an optical drive emulator:
#
#   rtcw/tools/make-disc.sh CONVERTED OUT [commands [steps]]
#
# CONVERTED is the folder with demomain/pak0.pk3 as convert.py wrote it, the
# commands go to the command line of the engine, e.g. "+spdevmap escape1".
# Steps are key presses by picture for tests, see RT_Steps().
# The image contains data of id Software: keep it to yourself.
# Needs the environment of KallistiOS and genisoimage.
set -eu
here=$(cd "$(dirname "$0")/../.." && pwd)
data=$(realpath "${1:?folder with demomain/pak0.pk3}")
out=${2:?output folder}
elf=${ELF:-$here/build/rtcw/dc/rtcw.elf}
: "${KOS_BASE:?Source the KOS environ.sh first}"
test -s "$data/demomain/pak0.pk3" || { echo "No $data/demomain/pak0.pk3" >&2; exit 1; }
test -s "$elf" || { echo "No $elf: make -C rtcw" >&2; exit 1; }
makeip="$KOS_BASE/utils/makeip/makeip"
test -x "$makeip" || make -C "$KOS_BASE/utils/makeip" >/dev/null
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/hd/demomain" "$work/ld"
sh-elf-objcopy -O binary -R .stack "$elf" "$work/hd/1ST_READ.BIN"
for pak in "$data"/demomain/pak*.pk3; do ln -s "$pak" "$work/hd/demomain/"; done
[[ -z ${3:-} ]] || echo "$3" > "$work/hd/rtcw.cmd"
[[ -z ${4:-} ]] || echo -n "$4" > "$work/hd/rtcw.steps"
"$makeip" -f -g "RTCW DREAMCAST TEST" -c "LOCAL TEST" "$work/IP.BIN" >/dev/null
genisoimage -quiet -f -l -r -D -C 0,45000 -V RTCW_DC -G "$work/IP.BIN" -o "$out/track03.iso" "$work/hd"
echo "Local test disc" > "$work/ld/README.TXT"
genisoimage -quiet -l -V RTCW_DC -o "$out/track01.iso" "$work/ld"
t1=$(( $(stat -c %s "$out/track01.iso") / 2048 ))
head -c $(( 300 * 2352 )) /dev/zero > "$out/track02.raw"
cat > "$out/disc.gdi" <<EOF
3
1 0 4 2048 track01.iso 0
2 $(( t1 + 150 )) 0 2352 track02.raw 0
3 45000 4 2048 track03.iso 0
EOF
echo "$out/disc.gdi - do not distribute"
