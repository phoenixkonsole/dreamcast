#!/bin/bash
# measure.sh WORK TAG SECONDS PROGRAM...: builds with STATS, then runs the programs in Flycast, three at a time.
# WORK is a folder outside of the repository. Leaves WORK/TAG.PROGRAM.log and .png and prints the last line of the statistics.
# FLYCAST, KEYS ("60:start"), WITH ("PROFILE=900 EXTRA=-DPLACES=64"), EVERY (seconds between the pictures), KEPT=1: no new build.
# A program that is a folder keeps its files on an SD card, as in the creator.
R=$(cd "$(dirname "$0")/../.." && pwd); W=$1; T=$2; L=$3; shift 3; mkdir -p "$W"; W=$(cd "$W" && pwd)
[ -n "$KOS_BASE" ] || source "${KOS_ENV:-/opt/toolchains/dc/kos/environ.sh}" >/dev/null
rm -f "$W/$T".*.log; set -e
if [ -z "$KEPT" ]; then
	rm -f "$R"/build/gamecube/dc-measure/{main,pages,jit}.o; make -s -j4 -C "$R/gamecube" NAME=-measure STATS=1 KEYS="$KEYS" $WITH >/dev/null
	sh-elf-objcopy -O binary -R .stack "$R/build/gamecube/gamecube-measure.elf" "$W/$T.bin"; cp "$R/build/gamecube/gamecube-measure.elf" "$W/$T.elf"
fi
set +e
one() { G=$(realpath "$1"); N=$(basename "${G%.*}"); O=$(mktemp -d "$W/run.XXXXXX")
	(cd "$R/tools/gdicreator"; python3 - "$G" "$O" "$W/$T.bin" <<'P'
import os, sys, shutil
from creator import gamecube as n
o = sys.argv[2]; f = o + "/res"; os.mkdir(f)
for x in ("IP.BIN", "LICENCE.TXT"): shutil.copy(n.FOLDER + "/" + x, f)
n.FOLDER = f; shutil.copy(sys.argv[3], f + "/1ST_READ.BIN")
n.build(sys.argv[1], o, ("gdi",), line=lambda *a: None)
P
	)
	FLYCAST=${FLYCAST:-$R/scripts/flycast-flatpak.sh} TAIL=1 timeout $((L+40)) "$R/cromag/tools/shots.sh" "$(ls "$O"/*_GDI/*.gdi | head -1)" "$O/shots" "$L" "${EVERY:-6}" >/dev/null 2>&1 || true
	cp "$O/shots/log.txt" "$W/$T.$N.all"; grep -a "GC \|PRO[FJ]\|xcept\|ssert\|^ r0" "$O/shots/log.txt" > "$W/$T.$N.log" || true; montage "$O"/shots/[0-9]*.png -tile 6x -geometry 240x180+2+2 "$W/$T.$N.png" 2>/dev/null || true
	echo "== $N: $(tail -1 "$W/$T.$N.log")"; rm -r "${O:?}"; }
i=0; for g in "$@"; do one "$g" & i=$((i+1)); [ $((i%3)) = 0 ] && wait; done; wait
