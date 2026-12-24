#!/usr/bin/env bash
# Tests yt_net.c on this PC, with stored answers and films made by ffmpeg:
#   browser/tests/youtube.sh SEARCH.json [WORDS]
# SEARCH.json: an answer of the search of YouTube. With WORDS it is asked itself.
# The folder build/browser/yt then works as EXTRA for scripts/test-browser.sh.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
answer=$(realpath "${1:?SEARCH.json}")
out=$here/../../build/browser/yt; mkdir -p "$out/yt"; cd "$out/yt"
cp "$answer" search.json
if [ ! -f a.m4a ]; then
    move="-movflags +dash+empty_moov+default_base_moof+global_sidx"
    ffmpeg -loglevel error -y -f lavfi -i "testsrc2=s=256x144:r=30:d=60" -c:v libx264 -profile:v main -b:v 100k -maxrate 150k \
        -bufsize 150k -g 150 -keyint_min 150 -sc_threshold 0 -pix_fmt yuv420p -frag_duration 5000000 $move v.mp4
    ffmpeg -loglevel error -y -f lavfi -i "aevalsrc=0.3*sin(2*PI*(220+110*sin(3*t))*t)|0.3*sin(2*PI*330*t):s=44100:d=60" \
        -c:a aac -b:a 128k -frag_duration 10000000 $move a.m4a
    ffmpeg -loglevel error -y -f lavfi -i "testsrc2=s=320x180:d=1" -frames:v 1 thumb.jpg
fi
python3 -I - <<'P'
import struct, json
def index(name):
    d = open(name, "rb").read(); p = 0
    while True:
        n, t = struct.unpack(">I4s", d[p:p + 8])
        if t == b"sidx": return {"start": str(p), "end": str(p + n - 1)}
        p += n
json.dump({"playabilityStatus": {"status": "OK"}, "streamingData": {"adaptiveFormats": [
    {"itag": 160, "url": "/ram/v.mp4", "indexRange": index("v.mp4")},
    {"itag": 140, "url": "/ram/a.m4a", "indexRange": index("a.m4a")}]}, "videoDetails": {"title": "Test film"}},
    open("player.json", "w"), separators=(",", ":"))
P
mkdir -p ../pc; sed 's|/ram/||g' player.json >../pc/player.json; cp search.json ../pc/; cp v.mp4 a.m4a ../pc/
${CC:-gcc} -g -O1 -fsanitize=address,undefined -Wall -Wextra -D_GNU_SOURCE -iquote "$here/../dc/include" "$here/youtube.c" "$here/../dc/yt_net.c" -o ../pc/test -lcurl
cd ../pc
export CURL_CA_BUNDLE=${CURL_CA_BUNDLE:-/etc/ssl/certs/ca-certificates.crt}
openssl req -x509 -newkey rsa:2048 -nodes -keyout /dev/null -out none.pem -subj /CN=none -days 2 2>/dev/null
timeout 100 ./test . v.out a.out ${2:+"$2"}
# the same samples as ffmpeg finds
ffmpeg -loglevel error -y -i v.mp4 -c copy -f data -map 0 v.ref; ffmpeg -loglevel error -y -i a.m4a -c copy -f data -map 0 a.ref
python3 -I - <<'P'
for n in "va":
    a, b = open(n + ".out", "rb").read(), open(n + ".ref", "rb").read()
    assert a.endswith(b) and len(a) - len(b) < 256, (n, len(a), len(b))
print("samples are the same as with ffmpeg")
P
