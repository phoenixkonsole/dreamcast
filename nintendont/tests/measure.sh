#!/bin/bash
# measure.sh WORK TAG SECONDS GAME.z64...: one build with STATS, then the games in Flycast, three at a time.
# WORK is a folder outside of the repository. Leaves WORK/TAG.GAME.log and .png, and prints for the second half of each run:
# the pace of the picture output (100 % = 60 per second), pictures shown per second, pictures made per 60, and what the PC makes.
# FLYCAST, KEYS, EXTRA (e.g. "PROFILE=230") as with the other scripts.
set -e; R=$(cd "$(dirname "$0")/../.." && pwd); W=$1; T=$2; L=$3; shift 3; mkdir -p "$W"; W=$(cd "$W" && pwd)
[ -n "$KOS_BASE" ] || source "${KOS_ENV:-/opt/toolchains/dc/kos/environ.sh}" >/dev/null
[ -n "$KEYS" ] || for i in $(seq 400 200 6000); do KEYS="$KEYS $i:start $((i+100)):a"; done; KEYS=${KEYS# }
rm -f "$R/build/nintendont/dc-measure/main.o"; make -s -j4 -C "$R/nintendont" NAME=-measure STATS=1 KEYS="$KEYS" $EXTRA >/dev/null
make -s -j4 -C "$R/nintendont/tests" all >/dev/null
sh-elf-objcopy -O binary -R .stack "$R/build/nintendont/nintendont-measure.elf" "$W/$T.bin"; cp "$R/build/nintendont/nintendont-measure.elf" "$W/$T.elf"
one() { G=$(realpath "$1"); N=$(basename "${G%.*}"); O=$(mktemp -d "$W/run.XXXXXX")
	(cd "$R/tools/gdicreator"; python3 - "$G" "$O" "$W/$T.bin" <<'P'
import sys, shutil
from creator import nintendont as n
o = sys.argv[2]; f = o + "/res"; shutil.copytree(n.FOLDER, f); n.FOLDER = f; shutil.copy(sys.argv[3], f + "/1ST_READ.BIN")
n.build(sys.argv[1], o, ("gdi",), line=lambda *a: None)
P
	)
	FLYCAST=${FLYCAST:-$R/scripts/flycast-flatpak.sh} TAIL=1 timeout $((L+40)) "$R/cromag/tools/shots.sh" "$(ls "$O"/*_GDI/*.gdi | head -1)" "$O/shots" "$L" "${EVERY:-6}" >/dev/null 2>&1 || true
	grep -a "N64\|PROF\|xcept\|ssert" "$O/shots/log.txt" > "$W/$T.$N.log" || true; montage "$O"/shots/[0-9]*.png -tile 6x -geometry 240x180+2+2 "$W/$T.$N.png" 2>/dev/null || true
	"$R/build/nintendont/host" "$G" -k "$KEYS" -n 3000 -g -o "$O" > "$W/$T.$N.pc" 2>&1 || true
	python3 - "$N" "$W/$T.$N" <<'P'
import re, sys
n, f = sys.argv[1:]; L = [tuple(map(int, x)) for x in re.findall(r'N64 (\d+): (\d+) ms.*?shown (\d+),.*?made (\d+)', open(f + '.log', errors='replace').read())]
H = {int(a): int(b) for a, b in re.findall(r'made (\d+) (\d+)', open(f + '.pc', errors='replace').read())}
if len(L) < 4: print(n, 'only %d lines' % len(L)); sys.exit()
k = L[len(L) // 2:]; ms = sum(x[1] for x in k); h = [H[x[0]] for x in k if x[0] in H]
print('%s to %d: pace %.0f %%, shown %.1f/s, made %.1f, pc %.1f' % (n, L[-1][0], 1e5 * len(k) / ms, 1e3 * sum(x[2] for x in k) / ms, sum(x[3] for x in k) / len(k), sum(h) / len(h) if h else -1))
P
	rm -r "${O:?}"; }
i=0; for g in "$@"; do one "$g" & i=$((i+1)); [ $((i%3)) = 0 ] && wait; done; wait
