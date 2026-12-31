#!/usr/bin/env bash
# Runs a disc in Flycast and films it, with sound.
#
#   FLYCAST=scripts/flycast-flatpak.sh neogeo/tests/film.sh disc.gdi OUT.mp4 [seconds]
#
# The log lies beside the film (OUT.log). The films show the games' graphics: only pass on what their authors allow.
# FAST=no: the drive takes its time.
# Needs Xvfb and ffmpeg.
set -eu
image=$(realpath "$1"); mkdir -p "$(dirname "$2")"; out=$(realpath -m "$2"); limit=${3:-40}; base=${out%.*}
runner=$(realpath "${FLYCAST:?Set FLYCAST to the emulator}")
home=$(mktemp -d); display=:$(( 100 + $$ % 20000 )); emu= film=
mkdir -p "$home/config" "$home/data"
Xvfb $display -screen 0 640x480x24 -nolisten tcp >/dev/null 2>&1 & screen=$!
trap '[ -z "$emu" ] || kill -9 $emu 2>/dev/null || true; kill $screen 2>/dev/null || true; wait 2>/dev/null || true; rm -rf -- "$home"' EXIT
sleep 1
HOME=$home XDG_CONFIG_HOME=$home/config XDG_DATA_HOME=$home/data XDG_RUNTIME_DIR=$home DISPLAY=$display \
SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=$home/sound.raw LIBGL_ALWAYS_SOFTWARE=1 "$runner" \
    -config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=${FAST:-yes},audio:backend=sdl2,window:width=640,window:height=480,config:rend.vsync=no${CONFIG:+,$CONFIG} \
    "$image" >"$base.log" 2>&1 & emu=$!
for _ in $(seq 100); do [ -s "$home/sound.raw" ] && break; sleep 0.05; done
ffmpeg -loglevel error -y -use_wallclock_as_timestamps 1 -f x11grab -draw_mouse 0 -framerate 60 -video_size 640x480 -i $display -t "$limit" -c:v libx264 -preset ultrafast -crf 14 "$home/v.mkv" & film=$!
wait $film || true; kill -9 $emu 2>/dev/null || true; wait $emu 2>/dev/null || true
ffmpeg -loglevel error -y -i "$home/v.mkv" -f s16le -ar 44100 -ac 2 -i "$home/sound.raw" -t "$limit" -c:v libx264 -preset veryfast -crf 20 -pix_fmt yuv420p -c:a aac -b:a 160k -movflags +faststart "$out"
grep -a 'xception\|ASSERT\|NEO stop' "$base.log" || true
