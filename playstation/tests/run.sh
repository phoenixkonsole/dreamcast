#!/usr/bin/env bash
# run.sh IMAGE OUT SECONDS [PICTURE]: a disc in Flycast until this many seconds are over or the emulator has done PICTURE pictures.
# OUT/log.txt is what it prints, OUT/NNN.png a picture every EVERY seconds (5); with REC=1 OUT/rec.mkv with sound in OUT/snd.raw.
# KEEP is a folder for what the console keeps, its VMUs.
# LAB is the folder with fast.so and snd.so from saturn/tests/dc. Needs Xvfb, ImageMagick or ffmpeg, FLYCAST.
set -u
image=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2"); limit=$3; last=${4:-999999999}
home=${KEEP:-$(mktemp -d)}; display=:$((100 + $$ % 20000)); mkdir -p $home/c $home/d; rm -f "$out"/[0-9]*.png
Xvfb $display -screen 0 640x480x24 -nolisten tcp >/dev/null 2>&1 & screen=$!
emu=; trap 'kill -9 $emu 2>/dev/null; kill $screen 2>/dev/null; wait 2>/dev/null; [ ${KEEP:-} ] || rm -rf -- "$home"' EXIT
sleep .5
HOME=$home XDG_CONFIG_HOME=$home/c XDG_DATA_HOME=$home/d XDG_RUNTIME_DIR=$home DISPLAY=$display FAST="$LAB/fast.so${REC:+:$LAB/snd.so}" SNDOUT="$out/snd.raw" \
SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1 LP_NUM_THREADS=${THREADS:-1} python3 -I "$LAB/runpty.py" "$out/log.txt" "$FLYCAST" \
	-config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=$([ ${REC:-} ] && echo alsa || echo null),window:width=640,window:height=480,config:rend.vsync=no,input:device1=0,input:device1.1=1${EXTRA:+,$EXTRA} "$image" >/dev/null 2>&1 & emu=$!
if [ ${REC:-} ]; then ffmpeg -loglevel error -y -f x11grab -draw_mouse 0 -framerate 60 -video_size 640x480 -i $display -copyts -c:v libx264 -preset ultrafast -crf 14 -threads 1 "$out/rec.mkv" </dev/null & rec=$!; fi
end=$((SECONDS + limit)); n=0; next=$((SECONDS + ${EVERY:-5}))
while kill -0 $emu 2>/dev/null && [ $SECONDS -lt $end ]; do
	sleep .5
	if [ $SECONDS -ge $next ] && [ -z "${REC:-}" ]; then ffmpeg -loglevel quiet -y -f x11grab -draw_mouse 0 -video_size 640x480 -i $display -frames:v 1 "$out/$(printf %03d $n).png" </dev/null; n=$((n + 1)); next=$((SECONDS + ${EVERY:-5})); fi
	p=$(grep -aoE '^PS [0-9]+:' "$out/log.txt" 2>/dev/null | tail -1 | tr -dc 0-9); [ ${p:-0} -ge $last ] && break
	grep -aqE 'ILLEGAL|kernel panic|Unhandled exc|has stopped|ASSERTION' "$out/log.txt" 2>/dev/null && break
done
[ ${REC:-} ] && { kill -INT $rec 2>/dev/null; wait $rec 2>/dev/null; }
pkill -9 -P $emu 2>/dev/null
exit 0
