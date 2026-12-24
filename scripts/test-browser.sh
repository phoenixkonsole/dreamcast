#!/usr/bin/env bash
# Makes a test disc of the browser and runs it in Flycast.
#   scripts/test-browser.sh [ADDRESS] [SECONDS]      (after browser/build.sh)
# Needs FLYCAST (see scripts/flycast-flatpak.sh) and numpy. PICTURE=file.png
# saves the screen at the end, EXTRA=folder adds files to the disc, NET=yes
# connects the emulated network adapter (needs Xvfb and ImageMagick). STEPS=script runs
# beside it on the same display (xdotool), CONFIG=... adds options of Flycast.
set -euo pipefail
cd "$(dirname "$0")/.."
url=${1:-file:///cd/res/welcome.html}
seconds=${2:-40}
build=build/browser
out=$build/${NAME:-test}        # NAME: several runs at the same time
mkdir -p $out
: "${KOS_BASE:?Source the KOS environ.sh first}"
res=$(ls -d $build/netsurf-all-*/netsurf/frontends/framebuffer/res)
rm -rf $out/disc; mkdir -p $out/disc/res
for f in default.css internal.css quirks.css adblock.css welcome.html licence.html credits.html netsurf.png; do
    cp -L "$res/$f" $out/disc/res/
done
cp -L "$res/en/Messages" $out/disc/res/
cat browser/Choices >$out/disc/res/Choices
echo "homepage_url:$url" >>$out/disc/res/Choices
[ -n "${NOREPORT:-}" ] || touch $out/disc/res/report
[ -z "${EXTRA:-}" ] || cp -r "$EXTRA"/. $out/disc/
sh-elf-objcopy -O binary -R .stack $build/netsurf.elf $out/1ST_READ.BIN
[ -x "$KOS_BASE/utils/makeip/makeip" ] || make -C "$KOS_BASE/utils/makeip" >/dev/null
"$KOS_BASE/utils/makeip/makeip" -f -g "BROWSER TEST" -c "LOCAL TEST" $out/IP.BIN >/dev/null
OUT=$out python3 - <<'P'
import os, sys
sys.path.insert(0, "tools/gdicreator")
from creator import image
out = os.environ["OUT"]
d = out + "/disc"
files = {os.path.relpath(os.path.join(r, f), d): os.path.join(r, f) for r, _, fs in os.walk(d) for f in fs}
rd = lambda n: open(out + "/" + n, "rb").read()
print(image.write_gdi(out + "/gdi", files, rd("1ST_READ.BIN"), rd("IP.BIN")))
P
log=$out/flycast.log
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
gdi=$(realpath $out/gdi/disc.gdi)
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=$tmp/data XDG_RUNTIME_DIR=$tmp SDL_AUDIODRIVER=dummy \
    LIBGL_ALWAYS_SOFTWARE=1
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
# DCNet off: the emulated adapter uses the network of this computer directly
run=("${FLYCAST:-flycast}" -config "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null,network:EmulateBBA=${NET:-no},network:DCNet=no${CONFIG:+,$CONFIG}" "$gdi")
if [ -n "${PICTURE:-}" ]; then
    display=:$((RANDOM % 500 + 100))
    Xvfb $display -screen 0 640x480x24 >/dev/null 2>&1 & xpid=$!
    sleep 1
    DISPLAY=$display SDL_VIDEODRIVER=x11 "${run[@]}" >$log 2>&1 & pid=$!
    [ -z "${STEPS:-}" ] || DISPLAY=$display bash "$STEPS" >$out/steps.log 2>&1 &
    sleep "$seconds"
    DISPLAY=$display import -window root "$PICTURE" || true
else
    SDL_VIDEODRIVER=offscreen "${run[@]}" >$log 2>&1 & pid=$!
    sleep "$seconds"
fi
kill $pid 2>/dev/null || true; sleep 1; kill -9 $pid 2>/dev/null || true
[ -z "${xpid:-}" ] || kill "$xpid"
grep -a -E '^\[DC\]|panic|rror|Out of' $log | tail -25
