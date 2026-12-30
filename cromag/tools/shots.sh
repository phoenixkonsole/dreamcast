#!/usr/bin/env bash
# Runs a disc in Flycast and takes a picture every few seconds.
#
#   FLYCAST=scripts/flycast-flatpak.sh cromag/tools/shots.sh disc.gdi OUTDIR [seconds] [between]
#
# PADS=1..4 controllers are connected. CONFIG=section:key=value,... more settings of Flycast. Needs Xvfb and ImageMagick.
set -eu
image=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2"); limit=${3:-60}; every=${4:-5}
runner=$(realpath "${FLYCAST:?Set FLYCAST to the emulator}")
home=$(mktemp -d); display=:$(( 100 + $$ % 800 )); emu=
mkdir -p "$home/config" "$home/data"; rm -f "$out"/[0-9]*.png
Xvfb $display -screen 0 640x480x24 -nolisten tcp >/dev/null 2>&1 & screen=$!
trap 'kill -9 $emu 2>/dev/null || true; kill $screen 2>/dev/null || true; wait 2>/dev/null || true; rm -rf -- "$home"' EXIT
sleep 1
devices=
for n in 1 2 3 4; do (( n <= ${PADS:-1} )) && devices+=,input:device$n=0,input:device$n.1=1 || devices+=,input:device$n=10; done
HOME=$home XDG_CONFIG_HOME=$home/config XDG_DATA_HOME=$home/data XDG_RUNTIME_DIR=$home DISPLAY=$display \
SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 "$runner" \
    -config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null,window:width=640,window:height=480,config:rend.vsync=no$devices${CONFIG:+,$CONFIG} \
    "$image" >"$out/log.txt" 2>&1 & emu=$!
start=$SECONDS; n=0
while (( SECONDS - start < limit )) && kill -0 $emu 2>/dev/null; do
    sleep "$every"
    n=$(( n + 1 )); import -display $display -window root "$out/$(printf %02d $n).png" 2>/dev/null || true
    grep -q 'CM fatal\|CM Game Fatal\|Unhandled exception\|ASSERTION FAILURE' "$out/log.txt" && break
done
grep -a '^CM\|xception\|PC \|ASSERT\|rror' "$out/log.txt" | tail -${TAIL:-40}
