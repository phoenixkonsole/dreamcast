#!/usr/bin/env bash
# A local disc image (GDI) for Flycast or an optical drive emulator:
#
#   avp/tools/make-disc.sh DATA OUT [steps]
#
# DATA has the folders marine, alien and/or predator, made with convert.py. The first one there is the program that starts.
# Steps press buttons by picture for tests, see sys/a_host.c.
# The image contains game data: keep it to yourself. Needs the environment of KallistiOS and genisoimage.
set -eu
here=$(cd "$(dirname "$0")/../.." && pwd)
data=$(realpath "${1:?folder with marine, alien and/or predator}")
out=${2:?output folder}
build=${BUILD:-$here/build/avp/dc}
: "${KOS_BASE:?Source the KOS environ.sh first}"
mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -r -- "$work"' EXIT
mkdir -p "$work/hd" "$work/ld"
for game in ${GAMES:-marine alien predator}; do
    [[ -d $data/$game ]] || continue
    ln -s "$data/$game" "$work/hd/$game"
    sh-elf-objcopy -O binary -R .stack "$build/$game.elf" "$work/hd/${game^^}.BIN"
    [[ -e $work/hd/1ST_READ.BIN ]] || cp "$work/hd/${game^^}.BIN" "$work/hd/1ST_READ.BIN"
done
[[ -z ${3:-} ]] || echo -n "$3" > "$work/hd/avp.steps"
[[ -z ${PLAN:-} ]] || echo -n "$PLAN" > "$work/hd/avp.plan"       # places for EXTRA=-DA_FILM, see sys/a_film.c
"$KOS_BASE/utils/makeip/makeip" -f -g "ALIENS VS PREDATOR TEST" -c "LOCAL TEST" "$work/IP.BIN" >/dev/null
genisoimage -quiet -f -l -r -D -C 0,45000 -V AVP_DC -G "$work/IP.BIN" -o "$out/track03.iso" "$work/hd"
echo "Local test disc" > "$work/ld/README.TXT"
genisoimage -quiet -l -V AVP_DC -o "$out/track01.iso" "$work/ld"
t1=$(( $(stat -c %s "$out/track01.iso") / 2048 ))
head -c $(( 300 * 2352 )) /dev/zero > "$out/track02.raw"
cat > "$out/disc.gdi" <<EOF
3
1 0 4 2048 track01.iso 0
2 $(( t1 + 150 )) 0 2352 track02.raw 0
3 45000 4 2048 track03.iso 0
EOF
echo "$out/disc.gdi - do not distribute"
