#!/usr/bin/env bash
# Starts a disc with a tour.txt in Flycast and takes a picture at every place.
# The pictures show the game's graphics: they stay on your computer.
#
#   FLYCAST=scripts/flycast-flatpak.sh mohaa/tools/tour.sh disc.gdi OUTDIR [seconds]
#
# WALK=n: a disc without tour, stops after n times 300 frames.
# SOUND=1: writes what is heard to sound.raw (44100 Hz, stereo, 16 bit).
# UNTIL=text: any other disc, stops when the text (a regular expression) is in the log.
# VIDEO=1: records the screen to video.mkv, 60 pictures a second (ffmpeg).
# CONFIG=section:name=value: more settings of Flycast (Dreamcast.RamMod32MB=yes for ALIGN=1).
# Needs Xvfb and ImageMagick.
set -eu
image=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2"); limit=${3:-50}
runner=$(realpath "${FLYCAST:?Set FLYCAST to the emulator}")
home=$(mktemp -d); display=:$(( 100 + $$ % 800 ))
mkdir -p "$home/config" "$home/data"
Xvfb $display -screen 0 640x480x24 -nolisten tcp >/dev/null 2>&1 & screen=$!
trap 'kill -9 $emu 2>/dev/null || true; [ -z "$film" ] || { kill -INT $film; wait $film; } 2>/dev/null || true; kill $screen 2>/dev/null || true; wait 2>/dev/null || true; rm -rf -- "$home"' EXIT
emu=; film=
sleep 1
[ -z "${VIDEO:-}" ] || { ffmpeg -loglevel error -y -use_wallclock_as_timestamps 1 -f x11grab -draw_mouse 0 -framerate 60 -video_size 640x480 -i $display -c:v libx264 -preset ultrafast -crf 12 "$out/video.mkv" & film=$!; }
HOME=$home XDG_CONFIG_HOME=$home/config XDG_DATA_HOME=$home/data XDG_RUNTIME_DIR=$home DISPLAY=$display \
SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=$([ -n "${SOUND:-}" ] && echo disk || echo dummy) SDL_DISKAUDIOFILE=$out/sound.raw LIBGL_ALWAYS_SOFTWARE=1 "$runner" \
    -config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=$([ -n "${SOUND:-}" ] && echo sdl2 || echo null),window:width=640,window:height=480${CONFIG:+,$CONFIG} \
    "$image" >"$out/log.txt" 2>&1 & emu=$!
taken=0; end=$(( SECONDS + limit ))
while (( SECONDS < end )) && kill -0 $emu 2>/dev/null; do
    now=$(grep -c '^\[moh\] place' "$out/log.txt" || true)
    if (( now > taken )); then
        import -display $display -window root "$out/place$taken.png"   # still the same place
        taken=$now
    fi
    [ -z "${WALK:-}" ] || (( $(grep -c '300 frames' "$out/log.txt") < WALK )) || { import -display $display -window root "$out/walk.png"; break; }
    [ -z "${UNTIL:-}" ] || ! grep -q "$UNTIL" "$out/log.txt" || { import -display $display -window root "$out/until.png"; break; }
    grep -q 'tour complete\|\[moh\] Error' "$out/log.txt" && break
    sleep 0.05
done
grep '^\[moh\]' "$out/log.txt" || tail -20 "$out/log.txt"
[ -z "${UNTIL:-}" ] || { grep -q "$UNTIL" "$out/log.txt"; exit; }
[ -n "${WALK:-}" ] && grep -q '300 frames' "$out/log.txt" || grep -q 'tour complete' "$out/log.txt"
