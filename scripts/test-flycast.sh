#!/usr/bin/env bash
# Linux, Flycast standalone. Exercise the no-disc startup path with HLE BIOS.
set -eu
cd "$(dirname "$0")/.."
elf="${1:-build/dc/doom3-flycast.elf}"
log="${2:-$(mktemp --suffix=.log)}"
echo "Flycast log: $log"
test -s "$elf" || { echo "Missing ELF: $elf" >&2; exit 1; }
runner=${FLYCAST:-flycast}
command -v "$runner" >/dev/null || { echo "Set FLYCAST to the emulator executable" >&2; exit 1; }
mkdir -p "$(dirname "$log")"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=$tmp/data XDG_RUNTIME_DIR=$tmp
mkdir -p "$XDG_CONFIG_HOME" "$XDG_DATA_HOME"
export SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy LIBGL_ALWAYS_SOFTWARE=1
rc=0
timeout -k 3 "${FLYCAST_TIMEOUT:-30}" "$runner" \
    -config config:Debug.SerialConsoleEnabled=yes,config:UseReios=yes,audio:backend=null \
    "$(realpath "$elf")" >"$log" 2>&1 || rc=$?
tail -n 25 "$log"
case "$rc" in
    0|124) ;;
    *) echo "Flycast exited with status $rc" >&2; exit 1 ;;
esac
awk '
    /\[DC\] main/ && stage==0 { stage=1 }
    /\[DC\] system ready/ && stage==1 { stage=2 }
    /Couldn.t load default.cfg/ && stage==2 { stage=3 }
    END { exit stage!=3 }
' "$log" || { echo "No-disc startup incomplete. See $log" >&2; exit 1; }
echo "Reached the expected missing-data error."
