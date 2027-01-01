#!/bin/bash
# measure.sh WORK TAG SECONDS DISC...: one build with STATS, then the discs in Flycast, JOBS (3) at a time.
# WORK is a folder outside of the repository. Leaves WORK/TAG.DISC.log and .png and prints for each disc the pace (100 % = 60 fields a
# second), the time that a field takes, and how many of the 60 pictures a second are shown.
# A file DISC.state beside a disc is where it starts (made on the PC: host/refhost.c, -S); a link to a disc can have another name.
# KEYS="300:start 320:-" (a P before it: PAL, 50 fields a second) for all, or a file DISC.keys beside the disc. WITH="PROFILE=1800" for make, FLYCAST as with the other scripts.
# Flycast has to keep what is drawn into textures, or pictures that the PowerVR drew cannot come back: hence CONFIG.
set -e; R=$(cd "$(dirname "$0")/../.." && pwd); W=$1; T=$2; L=$3; shift 3; mkdir -p "$W"; W=$(cd "$W" && pwd)
[ -n "$KOS_BASE" ] || source "${KOS_ENV:-/opt/toolchains/dc/kos/environ.sh}" >/dev/null
[ -n "$BUILT" ] || make -s -j4 -C "$R/threedo" NAME=-measure STATS=1 $WITH >/dev/null
sh-elf-objcopy -O binary -R .stack "$R/build/threedo/threedo-measure.elf" "$W/$T.bin"; cp "$R/build/threedo/threedo-measure.elf" "$W/$T.elf"
one() { G=$(realpath -s "$1"); N=$(basename "${G%.*}"); O=$(mktemp -d "$W/run.XXXXXX"); K=$KEYS; [ -f "${G%.*}.keys" ] && K=$(cat "${G%.*}.keys")
	(cd "$R/tools/gdicreator"; python3 - "$G" "$O" "$W/$T.bin" "$K" "${G%.*}.state" <<'P'
import os, sys, shutil
from creator import image, threedo as n
o = sys.argv[2]; d = n.discs(sys.argv[1])[0]; n.convert(d, o + "/game")
r = lambda name: os.path.join(n.FOLDER, name)
files = {"STATE.BIN": sys.argv[5]} if os.path.exists(sys.argv[5]) else {}
image.write_gdi(o + "/x_GDI", {"GAME001.3DO": o + "/game", "GAMES.LST": b"GAME001.3DO|" + d.title.encode() + b"\n", "BOOT.ROM": r("BOOT.ROM"), "KANJI.ROM": r("KANJI.ROM"), "KEYS.TXT": sys.argv[4].encode(), **files},
                open(sys.argv[3], "rb").read(), open(r("IP.BIN"), "rb").read(), lambda *a: None, "3DO", b"")
os.remove(o + "/game")
P
	)
	CONFIG="config:rend.RenderToTextureBuffer=yes${CONFIG:+,$CONFIG}" FLYCAST=${FLYCAST:-$R/scripts/flycast-flatpak.sh} TAIL=1 timeout $((L+40)) "$R/cromag/tools/shots.sh" "$(ls "$O"/*_GDI/*.gdi | head -1)" "$O/shots" "$L" "${EVERY:-6}" >/dev/null 2>&1 || true
	grep -a "3DO\|GPU\|PROF\|xcept\|ssert\|jit\|PC \|emit" "$O/shots/log.txt" > "$W/$T.$N.log" || true; montage "$O"/shots/[0-9]*.png -tile 6x -geometry 240x180+2+2 "$W/$T.$N.png" 2>/dev/null || true
	[ -n "$KEEP" ] && { mkdir -p "$W/$T.$N"; mv "$O"/shots/[0-9]*.png "$W/$T.$N"/; }
	python3 - "$N" "$W/$T.$N.log" "$K" <<'P'
import re, sys
n, f, keys = sys.argv[1:]; L = [tuple(map(int, x)) for x in re.findall(r'3DO (\d+): (\d+) ms, busy (\d+) .*?shown (\d+)', open(f, errors='replace').read())]
full = 1.2e5 if keys[:1] == 'P' else 1e5
if len(L) < 4: print(n, 'only %d lines' % len(L)); sys.exit()
k = L[2:] if len(L) > 4 else L[1:]; b = sorted(x[2] for x in k)
print('%-34s to %5d: pace %3.0f %%, worst second %3.0f %%, busy %4.1f ms, worst %4.1f, shown %.0f' % (n[:34], L[-1][0], full * len(k) / sum(x[1] for x in k), full / max(x[1] for x in k), sum(b) / len(b) / 1e3, b[-1] / 1e3, sum(x[3] for x in k) / len(k)))
P
	rm -r "${O:?}"; }
i=0; for g in "$@"; do [ $((i+=1)) -gt ${JOBS:-3} ] && { wait -n || true; }; one "$g" & done; wait
