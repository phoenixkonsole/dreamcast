#!/usr/bin/env bash
# Makes a test disc of the browser and runs it in Flycast.
#   scripts/test-browser.sh [ADDRESS] [SECONDS]      (after browser/build.sh)
# Needs FLYCAST (see scripts/flycast-flatpak.sh) and numpy. PICTURE=file.png
# saves the screen at the end, EXTRA=folder adds files to the disc, NET=yes
# connects the emulated network adapter (needs Xvfb and ImageMagick). STEPS=script runs
# beside it on the same display (xdotool), CONFIG=... adds options of Flycast,
# DATA=folder keeps the memory card, FORMAT=cdi, BROWSER_LANG=de, NOREPORT=yes: a disc as the creator makes it.
# OUT=build/browser-align runs the check of browser/align.sh, it needs CONFIG=config:Dreamcast.RamMod32MB=yes.
set -euo pipefail
cd "$(dirname "$0")/.."
url=${1:-file:///ram/start.html}
seconds=${2:-40}
build=${OUT:-build/browser}
out=$build/${NAME:-test}        # NAME: several runs at the same time
mkdir -p $out
: "${KOS_BASE:?Source the KOS environ.sh first}"
browser/creator.sh $out/res
OUT=$out URL=$url python3 - <<'P'
import os, sys
sys.path.insert(0, "tools/gdicreator")
from creator import browser
out, more = os.environ["OUT"], os.environ.get("EXTRA")
extra = {} if os.environ.get("NOREPORT") else {"res/report": b"1"}
if os.environ.get("BROWSER_LANG") == "de":
    extra["res/german"] = b"1"
if more:
    extra |= {os.path.relpath(os.path.join(r, f), more): os.path.join(r, f) for r, _, fs in os.walk(more) for f in fs}
print(*browser.build(out, [os.environ.get("FORMAT", "gdi")], os.environ["URL"], folder=out + "/res", extra=extra), sep="\n")
P
log=$out/flycast.log
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
case ${FORMAT:-gdi} in cdi) disc=$(realpath $out/Browser.cdi) ;; *) disc=$(realpath $out/Browser_GDI/disc.gdi) ;; esac
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=${DATA:-$tmp/data} XDG_RUNTIME_DIR=$tmp SDL_AUDIODRIVER=dummy \
    LIBGL_ALWAYS_SOFTWARE=1
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
# DCNet off: the emulated adapter uses the network of this computer directly
run=("${FLYCAST:-flycast}" -config "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null,network:EmulateBBA=${NET:-no},network:DCNet=no${CONFIG:+,$CONFIG}" "$disc")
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
