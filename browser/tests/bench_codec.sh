#!/usr/bin/env bash
# Builds the H.264 and AAC decoders of FFmpeg for the SH-4 with bench_codec.c.
#   browser/tests/bench_codec.sh VIDEO      -> build/browser/codec/bench.elf
# VIDEO: any film of about ten seconds with sound; ffmpeg makes the test files.
# Run the ELF in Flycast with the serial console and look for [BENCH].
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
video=$(realpath "${1:?VIDEO}")
out=$here/../../build/browser/codec; mkdir -p "$out"; cd "$out"
version=7.1.1
set +u; . "${KOS_DIR:-$HOME/kallistios}/environ.sh"; set -u
"$here/../ffmpeg.sh"
enc() {
    ffmpeg -loglevel error -y -t 10 -i "$video" -an -vf "scale=$1:$2" -c:v libx264 -profile:v main -b:v "$3" \
        -maxrate "$4" -bufsize "$4" -g 150 -f h264 "$5"
}
enc 256 144 100k 150k v144.h264
enc 426 240 240k 400k v240.h264
ffmpeg -loglevel error -y -t 10 -i "$video" -vn -ac 2 -ar 44100 -c:a aac -b:a 128k a.aac 2>/dev/null ||
    ffmpeg -loglevel error -y -f lavfi -i "aevalsrc=0.3*sin(2*PI*330*t)|0.1*random(1):s=44100:d=10" -c:a aac -b:a 128k a.aac
for f in "v144.h264 v144" "v240.h264 v240" "a.aac aac"; do
    set -- $f; "$KOS_BASE/utils/bin2o/bin2o" "$1" "$2" "$2.o"
done
kos-cc -O2 -I. -Iffmpeg-$version "$here/bench_codec.c" v144.o v240.o aac.o -o bench-debug.elf \
    libavcodec/libavcodec.a libavutil/libavutil.a -lm
sh-elf-strip -o bench.elf bench-debug.elf
sh-elf-size bench.elf
