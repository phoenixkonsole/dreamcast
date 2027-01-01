#!/usr/bin/env bash
# Runs a disc in Flycast and films it, with sound: each picture the console makes, at its time, see film.c.
#
#   FLYCAST=scripts/flycast-flatpak.sh neogeo/tests/film.sh disc.gdi OUT.mp4 [seconds]
#
# The log lies beside the film (OUT.log). The films show the games' graphics: only pass on what their authors allow.
# FAST=no: the drive takes its time.
# Needs Xvfb, ffmpeg and gcc.
set -eu
image=$(realpath "$1"); mkdir -p "$(dirname "$2")"; out=$(realpath -m "$2"); limit=${3:-40}; base=${out%.*}; here=$(dirname "$(realpath "$0")")
runner=$(realpath "${FLYCAST:?Set FLYCAST to the emulator}")
drive=${FAST:-yes}; home=$(mktemp -d); display=:$(( 100 + $$ % 20000 )); emu= film=
mkdir -p "$home/config" "$home/data"; gcc -O2 -shared -fPIC -o "$home/film.so" "$here/film.c" -ldl; mkfifo "$home/v"
Xvfb $display -screen 0 640x480x24 -nolisten tcp >/dev/null 2>&1 & screen=$!
trap '[ -z "$emu" ] || kill -9 $emu 2>/dev/null || true; [ -z "$film" ] || kill $film 2>/dev/null || true; kill $screen 2>/dev/null || true; wait 2>/dev/null || true; rm -rf -- "$home"' EXIT
sleep 1
ffmpeg -loglevel error -y -f rawvideo -pixel_format rgba -video_size 640x480 -framerate 59.826 -i "$home/v" -vf vflip -c:v libx264 -preset ultrafast -crf 14 "$home/v.mkv" & film=$!
FILM_V=$home/v FILM_A=$home/sound.raw FILM_L=$base.pictures FILM_END=$limit FAST=$home/film.so \
HOME=$home XDG_CONFIG_HOME=$home/config XDG_DATA_HOME=$home/data XDG_RUNTIME_DIR=$home DISPLAY=$display \
SDL_VIDEODRIVER=x11 LIBGL_ALWAYS_SOFTWARE=1 timeout -k 5 $(( limit * 6 + 60 )) "$runner" \
    -config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=$drive,config:rend.ThreadedRendering=no,config:pvr.AutoSkipFrame=0,audio:backend=alsa,window:width=640,window:height=480,config:rend.vsync=no${CONFIG:+,$CONFIG} \
    "$image" >"$base.log" 2>&1 & emu=$!
wait $emu || true; emu=; [ -s "$home/sound.raw" ] || { echo "no film: $base.log"; exit 1; }
wait $film || true; film=
ffmpeg -loglevel error -y -i "$home/v.mkv" -f s16le -ar 44100 -ac 2 -i "$home/sound.raw" -t "$limit" -c:v libx264 -preset veryfast -crf 20 -pix_fmt yuv420p -c:a aac -b:a 160k -movflags +faststart "$out"
grep -a 'xception\|ASSERT\|NEO stop' "$base.log" || true
