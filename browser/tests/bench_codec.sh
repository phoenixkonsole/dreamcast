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
if [ ! -d ffmpeg-$version ]; then
    curl -fLO https://ffmpeg.org/releases/ffmpeg-$version.tar.xz
    tar xJf ffmpeg-$version.tar.xz
    # tables for transforms of up to two million values take 17 MB, AAC needs 2048
    sed -i -E '/^ *SR_TABLE\((8192|[0-9]{5,})\)/d; /^DECL_SR_CODELET\((8192|[0-9]{5,}),/d; /&TX_NAME\(ff_tx_fft(8192|[0-9]{5,})_ns_def\)/d' \
        ffmpeg-$version/libavutil/tx_template.c
fi
[ -f config.mak ] || [ -f ffbuild/config.mak ] || ffmpeg-$version/configure --enable-cross-compile \
    --cross-prefix=sh-elf- --cc=kos-cc --ar=sh-elf-ar --arch=sh4 --target-os=none --disable-everything \
    --disable-programs --disable-doc --disable-network --disable-pthreads --disable-avdevice --disable-avformat \
    --disable-swscale --disable-swresample --disable-avfilter --disable-postproc --disable-debug \
    --disable-runtime-cpudetect --enable-small --enable-decoder=h264,aac --enable-parser=h264,aac \
    --disable-iconv --disable-zlib --optflags=-O3 \
    --extra-cflags="-Wno-error=incompatible-pointer-types -Wno-error=int-conversion"
make -j"$(nproc)" libavcodec/libavcodec.a libavutil/libavutil.a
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
