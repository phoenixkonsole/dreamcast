#!/usr/bin/env bash
# Starts a disc with a TOUR.TXT (make_disc.py) in Flycast and takes a picture at every place.
#
#   FLYCAST=scripts/flycast-flatpak.sh torcs/tools/tour.sh disc.gdi OUTDIR [seconds]
#
# Lines of TOUR.TXT: "race TRACK CAR VIEW SECONDS BEFORE" (bots drive, BEFORE seconds are left out; VIEW + 10: two pictures),
# "main 2", "setup 2", "options 1", "about 1": a menu for so many seconds.
# Needs Xvfb and ImageMagick.
set -eu
image=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2"); limit=${3:-60}
runner=$(realpath "${FLYCAST:?Set FLYCAST to the emulator}")
home=$(mktemp -d); display=:$(( 100 + $$ % 800 )); emu=
mkdir -p "$home/config" "$home/data"
Xvfb $display -screen 0 640x480x24 -nolisten tcp >/dev/null 2>&1 & screen=$!
trap 'kill -9 $emu 2>/dev/null || true; kill $screen 2>/dev/null || true; wait 2>/dev/null || true; rm -rf -- "$home"' EXIT
sleep 1
HOME=$home XDG_CONFIG_HOME=$home/config XDG_DATA_HOME=$home/data XDG_RUNTIME_DIR=$home DISPLAY=$display \
SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 "$runner" \
    -config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null,window:width=640,window:height=480 \
    "$image" >"$out/log.txt" 2>&1 & emu=$!
taken=0; end=$(( SECONDS + limit ))
while (( SECONDS < end )) && kill -0 $emu 2>/dev/null; do
    now=$(grep -c '^TC place' "$out/log.txt" || true)
    if (( now > taken )); then
        sleep 0.15
        import -display $display -window root "$out/place$taken.png"
        taken=$now
    fi
    grep -q 'tour complete\|TC failed' "$out/log.txt" && break
    sleep 0.05
done
grep '^TC' "$out/log.txt" || tail -20 "$out/log.txt"
grep -q 'tour complete' "$out/log.txt"
