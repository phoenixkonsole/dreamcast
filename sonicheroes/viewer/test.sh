#!/usr/bin/env bash
# Lets the viewer go through all files in Flycast and takes pictures of the screen.
#   sonicheroes/viewer/test.sh DATA OUTPUT [SECONDS]
# TOUR.TXT in DATA: only the places in it, see viewer.c. PLAY.TXT: buttons to press, see acted() there. BUILD=folder: for several at the same time.
# DATA: folder of tools/convert.py. Needs KallistiOS (environ.sh), FLYCAST (see scripts/flycast-flatpak.sh), Xvfb and ImageMagick.
set -euo pipefail
cd "$(dirname "$0")/../.."
data=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2") seconds=${3:-60}
build=${BUILD:-build/sonicheroes-tour}
make -s -C sonicheroes/viewer TOUR=1 B="$(realpath -m "$build")" DATA="$data" >/dev/null
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=$tmp/data XDG_RUNTIME_DIR=$tmp SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 SDL_VIDEODRIVER=x11
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"; : >"$out/log"
export DISPLAY=:$((RANDOM % 500 + 100))
Xvfb "$DISPLAY" -screen 0 640x480x24 >/dev/null 2>&1 & xpid=$!
sleep 1
"${FLYCAST:-scripts/flycast-flatpak.sh}" -config "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null" "$build/gdi/disc.gdi" >"$out/log" 2>&1 & pid=$!
(tail -n +1 -F --pid=$pid "$out/log" 2>/dev/null | while read -r tag name; do name=${name%$'\r'}
    case $tag in \[SHOT\]) import -window root "$out/$name.png" ;; \[QUIT\]) break ;; esac; done) &
start=$SECONDS
while (( SECONDS - start < seconds )) && ! grep -aqE '^\[QUIT\]|fatal|Unhandled|ASSERTION' "$out/log" && kill -0 $pid 2>/dev/null; do sleep 0.3; done
kill $pid 2>/dev/null || true; sleep 0.5; kill -9 $pid 2>/dev/null || true     # it does not always listen
kill $xpid 2>/dev/null || true
grep -a "SHV\|Unhandled\|ASSERT" "$out/log" || true
grep -aq '^\[QUIT\]' "$out/log"
