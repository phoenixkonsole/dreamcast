#!/usr/bin/env bash
# Baut ein GDI von SPALTZEIT für Flycast, GDEMU und MODE.
#
#   spaltzeit/scripts/make-disc.sh [AUSGABEORDNER [PROGRAMM.elf]]
#
# Braucht die KallistiOS-Umgebung und genisoimage. Neben dem
# Programm liegen die Datenpakete, eins gemeinsam und eins je Kapitel. Die Namensliste der Vorlagen liegt als CREDITS.TXT bei.
set -eu
cd "$(dirname "$0")/../.."
out=${1:-build/spaltzeit/disc}
elf=${2:-build/spaltzeit/spaltzeit.elf}
test -s "$elf" || { echo "Zuerst bauen: make -C spaltzeit" >&2; exit 1; }
: "${KOS_BASE:?KallistiOS-Umgebung fehlt: source environ.sh}"
makeip=$KOS_BASE/utils/makeip/makeip
test -x "$makeip" || make -C "$KOS_BASE/utils/makeip" >/dev/null
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$out" "$work/hd" "$work/ld"
sh-elf-objcopy -O binary -R .stack "$elf" "$work/hd/1ST_READ.BIN"
cp build/spaltzeit/pakete/*.pak "$work/hd/"
"$makeip" -f -g "SPALTZEIT" -c "HOMEBREW" "$work/IP.BIN" >/dev/null
genisoimage -quiet -l -C 0,45000 -V SPALTZEIT -G "$work/IP.BIN" -o "$out/track03.iso" "$work/hd"
echo "SPALTZEIT, Kapitel 1 bis 6" > "$work/ld/README.TXT"
cp spaltzeit/CREDITS.md "$work/ld/CREDITS.TXT"
genisoimage -quiet -l -V SPALTZEIT -o "$out/track01.iso" "$work/ld"
t1=$(( $(stat -c %s "$out/track01.iso") / 2048 ))
head -c $(( 300 * 2352 )) /dev/zero > "$out/track02.raw"
printf '3\n1 0 4 2048 track01.iso 0\n2 %d 0 2352 track02.raw 0\n3 45000 4 2048 track03.iso 0\n' $(( t1 + 150 )) > "$out/disc.gdi"
echo "Fertig: $out/disc.gdi"
