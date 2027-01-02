# mpeg.sh NAME FILM.m2v: how near the small pictures of mpeg.c are to those of ffmpeg
O=$(dirname "$2"); $O/mpeg "$2" $O/mpeg.yuv > $O/mpeg.txt || exit 1; S=$(sed 's/,.*//; s/ //g' $O/mpeg.txt)
ffmpeg -v error -y -lowres 1 -i "$2" -fps_mode passthrough -pix_fmt yuv420p -f rawvideo $O/mpeg.ref
W=${S%x*}; python3 - $O/mpeg.yuv $O/mpeg.ref $W ${S#*x} "$1: $(cat $O/mpeg.txt)" <<'P'
import sys, math
import numpy as np
w, h = int(sys.argv[3]), int(sys.argv[4]); n = w * h * 3 // 2; a, b = (np.fromfile(f, np.uint8) for f in sys.argv[1:3])
rows = b.size // (a.size // n) * 2 // 3 // w if a.size else 0; m = w * rows * 3 // 2; k = min(a.size // n, b.size // m)
e = [float(np.mean((a[i * n:i * n + w * rows].astype(int) - b[i * m:i * m + w * rows]) ** 2)) for i in range(k)]; d = [10 * math.log10(65025 / max(x, .01)) for x in e]
print(sys.argv[5]); print("   %d and %d pictures, likeness %.1f dB, the worst %.1f dB" % (a.size // n, b.size // m, sum(d) / max(k, 1), min(d, default=0))); c = [float(np.mean((a[i * n + w * h:][:w * rows // 4].astype(int) - b[i * m + w * rows:][:w * rows // 4]) ** 2)) for i in range(k)]; print("   colour %.1f dB" % (sum(10 * math.log10(65025 / max(x, .01)) for x in c) / max(k, 1))); sys.exit(not k or sum(d) / k < 48 or sum(c) / k > 3 or a.size // n != b.size // m)
P
