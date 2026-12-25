#!/usr/bin/env bash
# Builds jsrun with the JavaScript engine (after browser/build.sh fetched it).
#   browser/tests/js.sh pc FILE.js...       SH-4 for Linux, run with qemu-sh4
#   browser/tests/js.sh dc FILE.js          a disc, run in Flycast (FLYCAST=...)
# apt: qemu-user gcc-sh4-linux-gnu libc6-dev-sh4-cross. CFLAGS adds options.
set -euo pipefail
cd "$(dirname "$0")/../.."
kind=$1; shift
src=$(ls -d build/browser/quickjs-*/)
out=build/browser/js-$kind; mkdir -p "$out"
flags=(-w -D_GNU_SOURCE -DCONFIG_VERSION='"2025-09-13"' -mfsrra "-I$src" -Ibrowser/js ${CFLAGS:-})
if [ "$kind" = pc ]; then cc=(sh4-linux-gnu-gcc -O1)
else
    set +u; . "${KOS_DIR:-$HOME/kallistios}/environ.sh"; set -u
    cc=(kos-cc -O2 -Wno-error=incompatible-pointer-types)
fi
key="${flags[*]}"
[ "$(cat "$out/flags" 2>/dev/null)" = "$key" ] || { rm -f "$out"/*.o; echo "$key" >"$out/flags"; }
for f in "$src"{quickjs,libregexp,libunicode,cutils,dtoa}.c browser/tests/jsrun.c; do
    o=$out/$(basename "$f" .c).o
    [ "$o" -nt "$f" ] && { [[ $o != */quickjs.o ]] || [ -z "$(find browser/js "$src" -name '*.[ch]' -newer "$o")" ]; } && continue
    "${cc[@]}" "${flags[@]}" -c "$f" -o "$o" & pids+=($!)
done
for p in "${pids[@]:-}"; do [ -z "$p" ] || wait "$p"; done
if [ "$kind" = pc ]; then
    "${cc[@]}" -static "$out"/*.o -o "$out/jsrun" -lm
    [ $# = 0 ] || qemu-sh4 "$out/jsrun" "$@"
    exit
fi
"${cc[@]}" "$out"/*.o -o "$out/jsrun.elf" -lm
sh-elf-objcopy -O binary -R .stack "$out/jsrun.elf" "$out/1ST_READ.BIN"
"$KOS_BASE/utils/makeip/makeip" -f -g JSRUN "$out/IP.BIN" >/dev/null
OUT=$out JS=$1 python3 - <<'P'
import os, sys
sys.path.insert(0, "tools/gdicreator")
from creator import image, build
import inspect
out = os.environ["OUT"]
read = lambda n: open(n, "rb").read()
from creator import browser
browser.disc_files = lambda *a, **k: {}
browser.build(out, ["gdi"], "", folder=out, extra={"bench.js": read(os.environ["JS"])})
P
log=$out/flycast.log
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=$tmp/data XDG_RUNTIME_DIR=$tmp SDL_AUDIODRIVER=dummy \
    SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
"${FLYCAST:-flycast}" -config "config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,config:FastGDRomLoad=yes,audio:backend=null" \
    "$(realpath "$out/Browser_GDI/disc.gdi")" >"$log" 2>&1 & pid=$!
for _ in $(seq "${SECONDS_MAX:-45}"); do sleep 1; grep -aq 'bench end\|panic\|ASSERT' "$log" && break; done
kill $pid 2>/dev/null || true; sleep 1; kill -9 $pid 2>/dev/null || true
grep -a -v 'N\[\|I\[\|W\[' "$log" | sed -n '/start [0-9]* bytes/,$p' | head -60
