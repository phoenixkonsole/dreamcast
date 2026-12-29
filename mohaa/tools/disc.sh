#!/usr/bin/env bash
# Local GD-ROM image from the program and a folder of "make data".
# It contains data of the game: keep it to yourself.
#
#   disc.sh mohaa.elf CONVERTED OUTDIR [tour.txt | walk.txt]
set -eu
elf=$1; data=$2; out=$3; tour=${4:-}
: "${KOS_BASE:?Source the KOS environ.sh first}"
makeip="$KOS_BASE/utils/makeip/makeip"
[ -x "$makeip" ] || make -C "$KOS_BASE/utils/makeip" >/dev/null
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/hd" "$work/ld"
sh-elf-objcopy -O binary -R .stack "$elf" "$work/hd/1ST_READ.BIN"
for f in title.565 briefing.565 map.dat map.tex sounds.dat streams.dat main; do [ ! -e "$data/$f" ] || cp -rL "$data/$f" "$work/hd/"; done
# several maps: games.txt names them, each in a folder of its own
[ ! -e "$data/games.txt" ] || { cp "$data/games.txt" "$work/hd/"; awk '$1 == "map" { print $2 }' "$data/games.txt" | while read -r map; do cp -rL "$data/$map" "$work/hd/"; done; }
[ -z "$tour" ] || cp "$tour" "$work/hd/$(basename "$tour")"
"$makeip" -f -g "MOHAA DREAMCAST PORT" -c "LOCAL TEST" "$work/IP.BIN" >/dev/null
genisoimage -quiet -f -l -r -D -C 0,45000 -V MOHAA_DC -G "$work/IP.BIN" -o "$out/track03.iso" "$work/hd"
echo "local test disc" > "$work/ld/README.TXT"
genisoimage -quiet -l -V MOHAA_DC -o "$out/track01.iso" "$work/ld"
sectors=$(( $(stat -c %s "$out/track01.iso") / 2048 ))
head -c $(( 300 * 2352 )) /dev/zero > "$out/track02.raw"
printf '3\n1 0 4 2048 track01.iso 0\n2 %d 0 2352 track02.raw 0\n3 45000 4 2048 track03.iso 0\n' $(( sectors + 150 )) > "$out/disc.gdi"
echo "$out/disc.gdi - contains game data, do not pass it on"
