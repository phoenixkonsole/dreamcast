#!/usr/bin/env bash
# Runs a disc in Flycast and takes a picture every few seconds.
#
#   FLYCAST=scripts/flycast-flatpak.sh cromag/tools/shots.sh disc.gdi OUTDIR [seconds] [between]
#
# PADS=1..4 controllers are connected. Needs Xvfb and ImageMagick.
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
SNDOUT="$out/snd.raw" SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 "$runner" \
    -config ${EXTRA:-config:Dynarec.Enabled=yes},config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=alsa,window:width=640,window:height=480,config:rend.vsync=no$devices \
    "$image" >"$out/log.txt" 2>&1 & emu=$!
( tail -F -n +1 "$out/log.txt" 2>/dev/null | grep -a --line-buffered "^SAT [0-9]*:" | while read -r l; do echo "$(date +%s.%N) $l"; done > "$out/times.txt" ) & tl=$!
timeout -s INT $((limit + 5)) ffmpeg -loglevel error -y -f x11grab -draw_mouse 0 -framerate 60 -video_size 640x480 -i $display -copyts -c:v libx264 -preset ultrafast -crf 12 -threads 1 "$out/rec.mkv" &
rec=$!; sleep $limit; kill -INT $rec 2>/dev/null; wait $rec 2>/dev/null || true
pkill -P $tl 2>/dev/null; kill $tl 2>/dev/null || true
grep -a '^SAT\|xception\|PC \|ASSERT\|rror' "$out/log.txt" | tail -${TAIL:-40}
