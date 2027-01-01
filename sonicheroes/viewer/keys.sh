#!/usr/bin/env bash
# Presses the buttons of a controller in Flycast and takes a picture after each.
#   sonicheroes/viewer/keys.sh DATA OUTPUT "KEY[:SECONDS] ..."     keys: Up Down Left Right (pad), i j k l (stick), x c s d (A B X Y), f v (L R), Return (Start); a key without use, as z:5, only waits
# Needs what test.sh needs, and xdotool.
set -euo pipefail
cd "$(dirname "$0")/../.."
data=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2") build=${BUILD:-build/sonicheroes-keys}
make -s -C sonicheroes/viewer DATA="$data" B="$(realpath -m "$build")" >/dev/null
tmp=$(mktemp -d); trap 'kill $pid $xpid 2>/dev/null || true; sleep 0.5; kill -9 $pid 2>/dev/null || true; rm -rf -- "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=$tmp/data XDG_RUNTIME_DIR=$tmp SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy} LIBGL_ALWAYS_SOFTWARE=1 SDL_VIDEODRIVER=x11
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
export DISPLAY=:$((RANDOM % 500 + 100)); pid=
Xvfb "$DISPLAY" -screen 0 640x480x24 >/dev/null 2>&1 & xpid=$!
sleep 1
"${FLYCAST:-scripts/flycast-flatpak.sh}" -config "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes${AUDIO:-,audio:backend=null}" "$build/gdi/disc.gdi" >"$out/log" 2>&1 & pid=$!
for _ in $(seq 60); do grep -aq "SHV .* video memory free" "$out/log" && break; sleep 0.5; done
sleep 2; n=0
import -window root "$out/00-start.png"
for k in $3; do
    n=$((n + 1)) key=${k%%:*} time=0.15; [[ $k == *:* ]] && time=${k#*:}
    xdotool keydown "$key"; sleep "$time"; xdotool keyup "$key"; sleep 0.8
    import -window root "$out/$(printf %02d $n)-$key.png"
done
grep -a "SHV\|Unhandled\|ASSERT" "$out/log" || true
