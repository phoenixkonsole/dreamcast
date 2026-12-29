#!/usr/bin/env bash
# Runs the Descent 3 port in Flycast and takes pictures of the screen.
#   scripts/test-descent3.sh PAK [SECONDS]       PAK: d3.pak of the creator
# Needs FLYCAST (see scripts/flycast-flatpak.sh), Xvfb and ImageMagick.
# SHOTS="20 40": seconds for the pictures. STEPS=script runs beside it on the
# same display (xdotool). RAM32=yes: an extended console with 32 MB, only for
# the search of errors. NAME: several at a time. SCRIPT: file for descent3/sys/dc_test.cpp,
# which plays, asks for pictures and ends the run.
set -euo pipefail
cd "$(dirname "$0")/.."
pak=$(realpath "$1") seconds=${2:-60}
out=$(pwd)/build/descent3-test/${NAME:-test}
mkdir -p "$out"; rm -f "$out"/*.png "$out/log"; : >"$out/log"
: "${KOS_BASE:?Source the KOS environ.sh first}"
makeip="$KOS_BASE/utils/makeip/makeip"
[ -x "$makeip" ] || make -C "$KOS_BASE/utils/makeip" >/dev/null
sh-elf-objcopy -O binary -R .stack build/descent3-dreamcast/descent3.elf "$out/1ST_READ.BIN"
"$makeip" -f -g "DESCENT 3 TEST" -c "LOCAL TEST" "$out/IP.BIN" >/dev/null
OUT=$out PAK=$pak python3 - <<'P'
import os, sys
sys.path.insert(0, "tools/gdicreator")
from creator import image
out = os.environ["OUT"]
read = lambda p: open(p, "rb").read()
overlays = {n: read("build/descent3-dreamcast/" + n) for n in ("anarchy.ovl", "lan.ovl")}
image.write_gdi(out + "/GDI", dict({"d3.pak": os.environ["PAK"], **overlays}, **({"test.txt": read(os.environ["SCRIPT"])} if os.environ.get("SCRIPT") else {})), read(out + "/1ST_READ.BIN"), read(out + "/IP.BIN"), lambda a, b: None, "D3TEST", b"test")
P
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=${DATA:-$tmp/data} XDG_RUNTIME_DIR=$tmp SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
display=:$((RANDOM % 500 + 100))
Xvfb $display -screen 0 640x480x24 >/dev/null 2>&1 & xpid=$!
sleep 1
export DISPLAY=$display SDL_VIDEODRIVER=x11
"${FLYCAST:-flycast}" -config "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null${RAM32:+,config:Dreamcast.RamMod32MB=yes}${CONFIG:+,$CONFIG}" "$out/GDI/disc.gdi" >"$out/log" 2>&1 & pid=$!
[ -z "${STEPS:-}" ] || bash "$STEPS" >"$out/steps.log" 2>&1 &
start=$SECONDS
[ -z "${SCRIPT:-}" ] || (tail -n +1 -F --pid=$pid "$out/log" 2>/dev/null | while read -r tag name; do name=${name%$'\r'}
    case $tag in \[SHOT\]) import -window root "$out/$name.png" ;; \[QUIT\]) break ;; esac; done) &
for s in ${SHOTS:-} $seconds; do
    while (( SECONDS - start < s )) && ! grep -aq '^\[QUIT\]' "$out/log" && kill -0 $pid 2>/dev/null; do sleep 0.2; done
    [ -n "${SCRIPT:-}" ] || import -window root "$out/$s.png" || true
done
kill $pid 2>/dev/null || true; sleep 0.5; kill -9 $pid 2>/dev/null || true
kill $xpid
grep -a -v "^[0-9:]* .*\(REIOS\|COMMON\)" "$out/log" | tail -${LINES_SHOWN:-40}
