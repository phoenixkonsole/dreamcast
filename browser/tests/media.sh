#!/usr/bin/env bash
# Tests dc/media.c on this PC with films made by ffmpeg.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$here/../../build/browser/media; mkdir -p "$out"; cd "$out"
export CURL_CA_BUNDLE=${CURL_CA_BUNDLE:-/etc/ssl/certs/ca-certificates.crt}
if [ ! -f end.mp3 ]; then
    f() { ffmpeg -loglevel error -y "$@"; }
    in=(-f lavfi -i "testsrc2=s=320x180:r=25:d=40" -f lavfi -i "aevalsrc=0.3*sin(2*PI*(220+110*sin(3*t))*t)|0.3*sin(2*PI*330*t):s=44100:d=40")
    v=(-c:v libx264 -profile:v main -b:v 700k -g 50 -pix_fmt yuv420p)
    f "${in[@]}" "${v[@]}" -bf 2 -c:a aac -b:a 96k -movflags +faststart front.mp4
    f "${in[@]}" "${v[@]}" -bf 0 -c:a aac -b:a 96k back.mp4
    f -i front.mp4 -an -c copy silent.mp4
    f -i front.mp4 -vn -c copy sound.m4a
    f -i front.mp4 -vn -c:a libmp3lame -b:a 128k fixed.mp3
    f -i front.mp4 -vn -c:a libmp3lame -q:a 4 -ar 22050 -ac 1 -metadata title=Test end.mp3
fi
${CC:-gcc -m32} -g -O1 -fsanitize=address,undefined -Wall -Wextra -D_GNU_SOURCE -iquote "$here/../dc/include" "$here/media.c" "$here/../dc/media.c" "$here/../dc/yt_net.c" -o test -lcurl
for n in front.mp4 back.mp4 silent.mp4 sound.m4a fixed.mp3 end.mp3; do
    timeout 60 ./test $n o; timeout 60 ./test =$n m; timeout 60 ./test $n s 17000
    cmp o.v m.v; cmp o.a m.a
    for k in v a; do
        rm -f ref; ffmpeg -loglevel quiet -y -i $n -map 0:$k -c copy -f data ref || : >ref
        [ $k = v ] && f=1 || f=0
        cmp o.$k ref >/dev/null && echo "  $k: the same as with ffmpeg" || echo "  $k: DIFFERENT $(stat -c %s o.$k ref | xargs)"
    done
done
