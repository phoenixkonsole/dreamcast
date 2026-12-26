#!/usr/bin/env bash
# A local disc image (GDI) for Flycast or an optical drive emulator:
#
#   jediknight/tools/make-disc.sh jk2|ja CONVERTED OUT [commands [steps]]
#
# CONVERTED is the folder with demo/assets0.pk3 as convert.py wrote it, the commands go to the
# command line of the engine, e.g. "+map demo". Steps are for tests, see JK_Steps() in jk_sys.cpp.
# The image contains data of LucasArts and Raven: keep it to yourself.
# Needs the environment of KallistiOS and genisoimage. GPL-3.0-or-later.
set -eu
here=$(cd "$(dirname "$0")/../.." && pwd)
game=${1:?jk2 or ja}
data=$(realpath "${2:?folder with demo/assets0.pk3}")
out=${3:?output folder}
elf=${ELF:-$here/build/jediknight/$game/dc/$game.elf}
: "${KOS_BASE:?Source the KOS environ.sh first}"
test -s "$data/demo/assets0.pk3" || { echo "No $data/demo/assets0.pk3" >&2; exit 1; }
test -s "$elf" || { echo "No $elf: make -C jediknight dc GAME=$game" >&2; exit 1; }
makeip="$KOS_BASE/utils/makeip/makeip"
test -x "$makeip" || make -C "$KOS_BASE/utils/makeip" >/dev/null
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/hd/demo" "$work/ld"
sh-elf-objcopy -O binary -R .stack "$elf" "$work/hd/1ST_READ.BIN"
for f in assets0.pk3 sound.bnk music; do [[ ! -e $data/demo/$f ]] || ln -s "$data/demo/$f" "$work/hd/demo/"; done
[[ -z ${4:-} ]] || echo "$4" > "$work/hd/jk.cmd"
[[ -z ${5:-} ]] || echo -n "$5" > "$work/hd/jk.steps"
"$makeip" -f -g "JEDI KNIGHT TEST" -c "LOCAL TEST" "$work/IP.BIN" >/dev/null
genisoimage -quiet -f -l -r -D -C 0,45000 -V JEDI_DC -G "$work/IP.BIN" -o "$out/track03.iso" "$work/hd"
echo "Local test disc" > "$work/ld/README.TXT"
genisoimage -quiet -l -V JEDI_DC -o "$out/track01.iso" "$work/ld"
t1=$(( $(stat -c %s "$out/track01.iso") / 2048 ))
head -c $(( 300 * 2352 )) /dev/zero > "$out/track02.raw"
cat > "$out/disc.gdi" <<EOF
3
1 0 4 2048 track01.iso 0
2 $(( t1 + 150 )) 0 2352 track02.raw 0
3 45000 4 2048 track03.iso 0
EOF
echo "$out/disc.gdi - do not distribute"
