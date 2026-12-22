#!/usr/bin/env bash
# Linux, Flycast standalone. Exercise ELF startup or a local demo disc with HLE BIOS.
set -eu
cd "$(dirname "$0")/.."
demo=false
map=false
seconds=30
if [[ ${1:-} == --demo || ${1:-} == --map ]]; then
    demo=true
    [[ $1 == --map ]] && map=true
    seconds=180
    $map && seconds=900
    shift
    : "${1:?Supply the path to your local demo disc image}"
fi
image="${1:-build/dc/doom3-flycast.elf}"
log="${2:-$(mktemp --suffix=.log)}"
echo "Flycast log: $log"
test -s "$image" || { echo "Missing input: $image" >&2; exit 1; }
runner=${FLYCAST:-flycast}
command -v "$runner" >/dev/null || { echo "Set FLYCAST to the emulator executable" >&2; exit 1; }
mkdir -p "$(dirname "$log")"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=$tmp/data XDG_RUNTIME_DIR=$tmp
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1
rc=0
timeout -k 3 "${FLYCAST_TIMEOUT:-$seconds}" "$runner" \
    -config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,audio:backend=null \
    "$(realpath "$image")" >"$log" 2>&1 || rc=$?
tail -n 25 "$log"
case "$rc" in
    0|124) ;;
    *) echo "Flycast exited with status $rc" >&2; exit 1 ;;
esac
if [[ $map == true ]]; then
    # disc made with scripts/make-test-disc.sh --map NAME
    grep -E "^\[DC\] map: |^in use bytes|msec to load|Sys_Error|Out of memory" "$log" || true
    awk '
        /Out of memory|ASSERTION FAILURE|Sys_Error:|Flycast has stopped|bad_alloc/ { failed=1 }
        /\[DC\] map: 10 game frames run/ { loaded=1 }
        END { exit (failed || !loaded) }
    ' "$log" || { echo "Map load failed or incomplete. See $log" >&2; exit 1; }
    echo "Map loaded and ran 10 game frames."
    exit 0
fi
if [[ $demo == true ]]; then
    awk '
        /Out of memory|ASSERTION FAILURE|Sys_Error:|Flycast has stopped|bad_alloc/ { failed=1 }
        /\[DC\] main/ { if (stage) failed=1; stage=1 }
        /\[DC\] script VM ready/ && stage==1 { stage=2 }
        /\[DC\] headless session \(demo\)/ && stage==2 { stage=3 }
        /\[DC\] engine initialized/ && stage==3 { stage=4 }
        /\[DC\] PC menu ready/ && stage==4 { stage=5 }
        /\[DC\] first frame returned/ && stage==5 { stage=6 }
        /\[DC\] 300 frames returned/ && stage==6 { stage=7 }
        END { exit (failed || stage!=7) }
    ' "$log" || { echo "Demo startup failed or incomplete. See $log" >&2; exit 1; }
    echo "Demo loaded the PC menu and completed 300 engine frames."
    exit 0
fi
awk '
    /\[DC\] main/ && stage==0 { stage=1 }
    /\[DC\] system ready/ && stage==1 { stage=2 }
    /Couldn.t load default.cfg/ && stage==2 { stage=3 }
    END { exit stage!=3 }
' "$log" || { echo "No-disc startup incomplete. See $log" >&2; exit 1; }
echo "Reached the expected missing-data error."
