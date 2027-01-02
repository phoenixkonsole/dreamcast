#!/bin/bash
# measure.sh WORK TAG SECONDS PROGRAM...: builds with STATS, then runs the programs in Flycast, three at a time.
# WORK is a folder outside of the repository. Leaves WORK/TAG.PROGRAM.log and .png and prints the last line of the statistics.
# PROGRAM can be DISC.iso:PATH for another program of a disc than the one it starts.
# FLYCAST, KEYS ("60:start"), WITH ("PROFILE=900"), EVERY (seconds between the pictures), FILMS (own, short, original: see creator/ps2films.py).
R=$(cd "$(dirname "$0")/../.." && pwd); W=$1; T=$2; L=$3; shift 3; mkdir -p "$W"; W=$(cd "$W" && pwd)
[ -n "$KOS_BASE" ] || source "${KOS_ENV:-/opt/toolchains/dc/kos/environ.sh}" >/dev/null
set -e; rm -f "$R"/build/ps2/dc-measure/{main,ee,film}.o; make -s -j8 -C "$R/ps2" NAME=-measure STATS=1 KEYS="$KEYS" $WITH >/dev/null
sh-elf-objcopy -O binary -R .stack "$R/build/ps2/ps2-measure.elf" "$W/$T.bin"; cp "$R/build/ps2/ps2-measure.elf" "$W/$T.elf"
set +e
one() { G=$(realpath "${1%%.iso:*}$([[ $1 = *.iso:* ]] && echo .iso)"); M=; [[ $1 = *.iso:* ]] && M=${1#*.iso:}; N=$(basename "${M:-${G%.*}}"); N=${N%.*}; O=$(mktemp -d "$W/run.XXXXXX")
	(cd "$R/tools/gdicreator"; python3 - "$G" "$O" "$W/$T.bin" "$M" <<'P'
import os, sys, shutil
from creator import ps2 as n
o = sys.argv[2]; f = o + "/res"; os.mkdir(f)
for x in ("IP.BIN", "LICENCE.TXT"): shutil.copy(n.FOLDER + "/" + x, f)
n.FOLDER = f; shutil.copy(sys.argv[3], f + "/1ST_READ.BIN")
it = n._look(sys.argv[1])
if sys.argv[4]: it = [it[0]._replace(member=sys.argv[4])]
n.programs = lambda _: it      # this one, with the files of its folder
n.build(os.path.dirname(sys.argv[1]), o, ("gdi",), line=lambda *a: None, films=os.environ.get("FILMS", "own"))
P
	)
	FLYCAST=${FLYCAST:-$R/scripts/flycast-flatpak.sh} TAIL=1 timeout $((L+40)) "$R/cromag/tools/shots.sh" "$(ls "$O"/*_GDI/*.gdi | head -1)" "$O/shots" "$L" "${EVERY:-6}" >/dev/null 2>&1 || true
	grep -a "PS2\|PROF\|PROG\|xcept\|ssert\|^ r0" "$O/shots/log.txt" > "$W/$T.$N.log" || true; montage "$O"/shots/[0-9]*.png -tile 6x -geometry 240x180+2+2 "$W/$T.$N.png" 2>/dev/null || true
	echo "== $N: $(tail -1 "$W/$T.$N.log")"; rm -r "${O:?}"; }
i=0; for g in "$@"; do one "$g" & i=$((i+1)); [ $((i%3)) = 0 ] && wait; done; wait
