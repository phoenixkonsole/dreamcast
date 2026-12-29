#!/usr/bin/env bash
# Builds the decoders for H.264, AAC and MP3 of FFmpeg (LGPL 2.1) for the SH-4:
#   browser/ffmpeg.sh       -> build/browser/codec/{libavcodec,libavutil}/*.a
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${OUT:-$here/../build/browser}/codec; mkdir -p "$out"; cd "$out"
version=7.1.1
sum=733984395e0dbbe5c046abda2dc49a5544e7e0e1e2366bba849222ae9e3a03b1
set +u; . "${KOS_DIR:-$HOME/kallistios}/environ.sh"; set -u
export KOS_CFLAGS="$KOS_CFLAGS -fno-strict-aliasing"     # see build.sh
if [ ! -d ffmpeg-$version ]; then
    [ -f ffmpeg-$version.tar.xz ] || curl -fLO https://ffmpeg.org/releases/ffmpeg-$version.tar.xz
    echo "$sum  ffmpeg-$version.tar.xz" | sha256sum -c -
    tar xJf ffmpeg-$version.tar.xz
    python3 "$here/ffmpeg_slim.py" ffmpeg-$version
fi
grep -qs '^CONFIG_MP3FLOAT_DECODER=yes' ffbuild/config.mak || ffmpeg-$version/configure --enable-cross-compile \
    --cross-prefix=sh-elf- --cc=kos-cc --ar=sh-elf-ar --arch=sh4 --target-os=none --disable-everything \
    --disable-programs --disable-doc --disable-network --disable-pthreads --disable-avdevice --disable-avformat \
    --disable-swscale --disable-swresample --disable-avfilter --disable-postproc --disable-debug \
    --disable-runtime-cpudetect --enable-small --enable-decoder=h264,aac,mp3float --enable-parser=h264,aac \
    --disable-iconv --disable-zlib --optflags=-O3 \
    --extra-cflags="-Wno-error=incompatible-pointer-types -Wno-error=int-conversion"
make -j"${JOBS:-$(nproc)}" libavcodec/libavcodec.a libavutil/libavutil.a
