#!/usr/bin/env bash
# Runs the port of Aliens versus Predator in Flycast.
#   scripts/test-avp.sh DATA NAME "steps" [SECONDS]
# DATA: folder with marine, alien and/or predator from avp/tools/convert.py. Steps: see avp/sys/a_host.c, and =N takes a
# picture of the screen in picture N, !N ends the test. Pictures and the log go to build/avp-test/NAME.
# Needs FLYCAST (see scripts/flycast-flatpak.sh), Xvfb and ImageMagick. GAMES="alien": only this one.
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(pwd)/build/avp-test/$2 seconds=${4:-60}
mkdir -p "$out"; rm -f "$out"/*.png; : >"$out/log"
avp/tools/make-disc.sh "$1" "$out" "$3" >/dev/null
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=${DATA_HOME:-$tmp/data} XDG_RUNTIME_DIR=$tmp SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
display=:$((RANDOM % 500 + 100))
Xvfb $display -screen 0 640x480x24 >/dev/null 2>&1 & xpid=$!
sleep 1
export DISPLAY=$display SDL_VIDEODRIVER=x11
"${FLYCAST:-scripts/flycast-flatpak.sh}" -config "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null${CONFIG:+,$CONFIG}" "$out/disc.gdi" >"$out/log" 2>&1 & pid=$!
(tail -n +1 -F --pid=$pid "$out/log" 2>/dev/null | while read -r tag name; do name=${name%$'\r'}
    case $tag in \[SHOT\]) import -window root "$out/$name.png" ;; \[QUIT\]) break ;; esac; done) &
start=$SECONDS
while (( SECONDS - start < seconds )) && ! grep -aqE '^\[QUIT\]|FATAL|Unhandled|ASSERTION' "$out/log" && kill -0 $pid 2>/dev/null; do sleep 0.3; done
import -window root "$out/end.png" || true
kill $pid 2>/dev/null || true; sleep 0.5; kill -9 $pid 2>/dev/null || true
kill $xpid
rm -f "$out"/track0?.* "$out/disc.gdi"
grep -a "^\[\|PC\|Unhandled\|ASSERT" "$out/log" | grep -v "^\[AT\]" | tail -${LINES_SHOWN:-40}
