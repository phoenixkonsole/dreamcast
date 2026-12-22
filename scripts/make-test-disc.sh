#!/usr/bin/env bash
# Build a LOCAL, bootable GD-ROM image (GDI) for the Flycast demo test:
# the current SH-4 build as 1ST_READ.BIN plus your own demo data.
#
#   scripts/make-test-disc.sh [--map NAME] [--overlay DIR] /path/to/demo/demo00.pk4 [out/test-disc]
#   FLYCAST=... scripts/test-flycast.sh --demo out/test-disc/disc.gdi
#
# --map NAME writes demo/dc_startup.cfg, which the engine runs after start-up
# ("map NAME"); scripts/test-flycast.sh --map then checks the map load.
# --overlay DIR adds the converter's engine overlay (convert.py engine) on top
# of demo/: loose files there take precedence over the ones in the pk4.
#
# The image contains id Software's demo data. Its license does not allow
# passing it on: keep the image to yourself. out/ is excluded from git.
#
# Needs: KOS environment (sh-elf-objcopy, makeip from $KOS_BASE/utils/makeip),
# genisoimage. Layout: track 1 small data track, track 2 short audio track,
# track 3 at LBA 45000 (high-density area) with IP.BIN and the file system.
set -eu
cd "$(dirname "$0")/.."
map=
overlay=
while [[ ${1:-} == --* ]]; do
    case $1 in
        --map) map="${2:?--map needs a map name, e.g. game/demo_mars_city1}" ;;
        --overlay) overlay="${2:?--overlay needs the output folder of convert.py engine}" ;;
        *) echo "Unknown option $1" >&2; exit 1 ;;
    esac
    shift 2
done
pk4="${1:?Supply the path to your own demo/demo00.pk4}"
out="${2:-out/test-disc}"
elf="${ELF:-build/dc/doom3.elf}"
test -s "$pk4" || { echo "Missing demo data: $pk4" >&2; exit 1; }
test -s "$elf" || { echo "Missing $elf: run make -C dc first" >&2; exit 1; }
: "${KOS_BASE:?Source the KOS environ.sh first}"
makeip="$KOS_BASE/utils/makeip/makeip"
test -x "$makeip" || make -C "$KOS_BASE/utils/makeip" >/dev/null
command -v genisoimage >/dev/null || { echo "Install genisoimage" >&2; exit 1; }

mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

# boot files: the GD-ROM area boots an unscrambled binary
mkdir -p "$work/hd/demo" "$work/ld"
sh-elf-objcopy -O binary -R .stack "$elf" "$work/hd/1ST_READ.BIN"
ln -s "$(realpath "$pk4")" "$work/hd/demo/demo00.pk4"
if [[ -n $overlay ]]; then
    cp -rL "$overlay"/. "$work/hd/demo/"
fi
if [[ -n $map ]]; then
    printf 'map %s\n' "$map" > "$work/hd/demo/dc_startup.cfg"
fi
"$makeip" -f -g "DOOM 3 DREAMCAST TEST" -c "LOCAL TEST" "$work/IP.BIN" >/dev/null

python3 scripts/disc_index.py reserve "$work/hd"
# track 3: ISO 9660 whose sectors start at LBA 45000, IP.BIN in the system area
genisoimage -quiet -f -l -r -C 0,45000 -V DOOM3_DC -G "$work/IP.BIN" \
    -o "$out/track03.iso" "$work/hd"
python3 scripts/disc_index.py fill "$out/track03.iso" 45000

# track 1: small data track for the low-density area
echo "Doom 3 Dreamcast port - local test disc" > "$work/ld/README.TXT"
genisoimage -quiet -l -V DOOM3_DC -o "$out/track01.iso" "$work/ld"
t1=$(( $(stat -c %s "$out/track01.iso") / 2048 ))

# track 2: four seconds of silence
head -c $(( 300 * 2352 )) /dev/zero > "$out/track02.raw"

cat > "$out/disc.gdi" <<EOF
3
1 0 4 2048 track01.iso 0
2 $(( t1 + 150 )) 0 2352 track02.raw 0
3 45000 4 2048 track03.iso 0
EOF
echo "Local test disc: $out/disc.gdi${map:+ (starts map $map)} ($(du -sh "$out" | cut -f1)) - do not distribute"
