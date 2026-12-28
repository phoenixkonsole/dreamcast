#!/usr/bin/env bash
# A local disc image (GDI) for Flycast or an optical drive emulator:
#
#   quake2/tools/make-disc.sh DATA.Q2D OUT [commands [steps]]
#
# The commands go to the engine, e.g. "+map demo1". Steps are console commands and buttons by picture
# for tests, see Q_Steps(). ELF=... takes another program than build/quake2/dc/quake2.elf,
# ONLINE=file its online.txt (see quake2/online/README.md).
# The image contains game data: keep it to yourself. Needs the environment of KallistiOS and genisoimage.
set -eu
here=$(cd "$(dirname "$0")/../.." && pwd)
data=$(realpath "${1:?data.q2d}")
out=${2:?output folder}
elf=${ELF:-$here/build/quake2/dc/quake2.elf}
: "${KOS_BASE:?Source the KOS environ.sh first}"
test -s "$elf" || { echo "No $elf: make -C quake2" >&2; exit 1; }
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -r -- "$work"' EXIT
mkdir -p "$work/hd" "$work/ld"
sh-elf-objcopy -O binary -R .stack "$elf" "$work/hd/1ST_READ.BIN"
ln -s "$data" "$work/hd/data.q2d"
[[ -z ${3:-} ]] || echo "$3" > "$work/hd/q2.cmd"
[[ -z ${4:-} ]] || echo -n "$4" > "$work/hd/q2.steps"
[[ -z ${ONLINE:-} ]] || cp "$ONLINE" "$work/hd/online.txt"
"$KOS_BASE/utils/makeip/makeip" -f -g "QUAKE II TEST" -c "LOCAL TEST" "$work/IP.BIN" >/dev/null
genisoimage -quiet -f -l -r -D -C 0,45000 -V Q2_DC -G "$work/IP.BIN" -o "$out/track03.iso" "$work/hd"
echo "Local test disc" > "$work/ld/README.TXT"
genisoimage -quiet -l -V Q2_DC -o "$out/track01.iso" "$work/ld"
t1=$(( $(stat -c %s "$out/track01.iso") / 2048 ))
head -c $(( 300 * 2352 )) /dev/zero > "$out/track02.raw"
cat > "$out/disc.gdi" <<EOF
3
1 0 4 2048 track01.iso 0
2 $(( t1 + 150 )) 0 2352 track02.raw 0
3 45000 4 2048 track03.iso 0
EOF
echo "$out/disc.gdi - do not distribute"
