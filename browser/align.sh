#!/usr/bin/env bash
# Builds the browser with a check of every memory access. The SH-4 stops at an
# address that does not fit the type, Flycast goes on; here it says [ALIGN].
#   browser/align.sh        -> build/browser-align/netsurf.elf
#   OUT=build/browser-align NAME=x PICTURE=x.png CONFIG=Dreamcast.RamMod32MB=yes scripts/test-browser.sh ...
# The libraries are built with it as well, in a copy of KallistiOS. Not checked:
# KallistiOS and newlib themselves (only the functions in ALIGN_WRAP), assembler
# and what the JIT makes (scripts in qemu-sh4 with prctl(PR_SET_UNALIGN) do that).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${OUT:-$here/../build/browser-align}; mkdir -p "$out"; out=$(cd "$out" && pwd)
kos=${KOS_DIR:-$HOME/kallistios}; ports=${KOS_PORTS:-$HOME/kos-ports}
if [ ! -d "$out/kos" ]; then
    mkdir "$out/kos" "$out/ports"
    tar cf - -C "$kos" --exclude ./.git --exclude ./examples --exclude ./utils/kos-chain --exclude ./doc . | tar xf - -C "$out/kos"
    tar cf - -C "$ports/" --exclude ./.git . | tar xf - -C "$out/ports"
    sed -i "s|^export KOS_BASE=.*|export KOS_BASE=\"$out/kos\"|; s|^export KOS_PORTS=.*|export KOS_PORTS=\"$out/ports\"|" "$out/kos/environ.sh"
    sed -i 's|^\. \${KOS_BASE}/env/environ_base.sh|export KOS_CFLAGS="${KOS_CFLAGS} -fsanitize=alignment"\n&|' "$out/kos/environ.sh"
    # for the test programs of the libraries, align_dc.c has the real ones
    echo 'void __ubsan_handle_type_mismatch_v1(void *d, void *a) {} void __ubsan_handle_type_mismatch_v1_abort(void *d, void *a) {}' >"$out/stub.c"
    (set +u; . "$out/kos/environ.sh"; kos-cc $KOS_CFLAGS -w -c "$out/stub.c" -o "$out/stub.o" && kos-ar r "$out/kos/lib/dreamcast/libkallisti.a" "$out/stub.o")
fi
for f in "$here/../build/browser"/{netsurf-all-*.tar.gz,quickjs-*.tar.xz,codec/ffmpeg-*.tar.xz}; do
    [ -f "$f" ] || continue
    to=$out; case $f in */codec/*) to=$out/codec ;; esac
    mkdir -p "$to"; [ -e "$to/${f##*/}" ] || cp "$f" "$to/"
done
export ALIGN=1 OUT=$out KOS_DIR=$out/kos KOS_PORTS=$out/ports
export ALIGN_WRAP="mat_load mat_store mat_apply pvr_prim pvr_txr_load sq_cpy spu_memload_sq cdrom_stream_request cdrom_read_sectors_ex"
exec "$here/build.sh"
