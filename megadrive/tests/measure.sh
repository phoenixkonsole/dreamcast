#!/bin/bash
# measure.sh WORK TAG SECONDS GAME...: one build with STATS, then each game on its own disc in Flycast, JOBS (3) at a time.
# WORK is a folder outside of the repository. Leaves WORK/TAG.GAME.log and .png, and prints for the second half of each run: the pace
# (100 % = 60 pictures each second, 50 for PAL), pictures shown, and the part of the time the processor was busy.
# HANDS (presses in the menus), KEYS, EXTRA (e.g. "PROFILE=600"), FLYCAST as with the other scripts.
set -e; R=$(cd "$(dirname "$0")/../.." && pwd); W=$1; T=$2; L=$3; shift 3; mkdir -p "$W"; W=$(cd "$W" && pwd)
: "${KOS_BASE:?source environ.sh first}"
KEYS=${KEYS-"300:start 420:start 540:a 660:start 720-760:right 800:c 900-1000:right 1100:b"}
make -s -j4 -C "$R/megadrive" NAME="-$T" STATS=1 KEYS="$KEYS" HANDS="$HANDS" $EXTRA > "$W/$T.make" 2>&1 || { tail -20 "$W/$T.make"; exit 1; }
mkdir -p "$W/$T.res"; sh-elf-objcopy -O binary -R .stack "$R/build/megadrive/megadrive-$T.elf" "$W/$T.res/1ST_READ.BIN"
"$KOS_BASE/utils/makeip/makeip" -f -g "MEGA DRIVE EMULATOR" -c "TEST" "$W/$T.res/IP.BIN" >/dev/null; echo test > "$W/$T.res/LICENCE.TXT"
one() { G=$(realpath "$1"); N=$(basename "${1%.*}"); O=$(mktemp -d "$W/run.XXXXXX")
	(cd "$R/tools/gdicreator"; python3 - "$G" "$O" "$W/$T.res" <<'P'
import sys
from creator import megadrive as m, image; image.COMPACT = True
m.FOLDER = sys.argv[3]; m.build(sys.argv[1], sys.argv[2], ("gdi",), line=lambda *a: None)
P
	) || true
	FLYCAST=${FLYCAST:-$R/scripts/flycast-flatpak.sh} TAIL=1 timeout $((L+40)) "$R/cromag/tools/shots.sh" "$(ls "$O"/*_GDI/*.gdi | head -1)" "$O/shots" "$L" "${EVERY:-5}" >/dev/null 2>&1 || true
	grep -a "^MD\|MARS\|32X:\|SH-2 [01]\|PROF\|xcept\|ssert\|PC \|R[0-9]" "$O/shots/log.txt" > "$W/$T.$N.log" || true; montage "$O"/shots/[0-9]*.png -tile 6x -geometry 320x240+2+2 "$W/$T.$N.png" 2>/dev/null || true
	python3 - "$N" "$W/$T.$N.log" <<'P'
import re, sys
n, f = sys.argv[1:]; s = open(f, errors='replace').read(); L = [tuple(map(int, x)) for x in re.findall(r'MD (\d+): (\d+) ms for 60, busy (\d+), shown (\d+), video (\d+)', s)]
if len(L) < 4: print(n, 'only %d lines' % len(L)); sys.exit()
k = L[len(L) // 2:]; ms = sum(x[1] for x in k); full = 1200 if ' PAL' in s else 1001
print('%-28s to %5d: pace %5.1f %%, shown %4.1f/60, busy %4.0f %%, video %3.0f ms' % (n[:28], L[-1][0], 100. * full * len(k) / ms, sum(x[3] for x in k) / len(k), 100. * sum(x[2] for x in k) / ms, sum(x[4] for x in k) / len(k)))
P
	rm -r "${O:?}"; }
i=0; for g in "$@"; do one "$g" & i=$((i+1)); [ $((i%${JOBS:-3})) = 0 ] && wait; done; wait
