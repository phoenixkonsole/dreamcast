#!/usr/bin/env bash
# Puts free Windows and Amiga programs on the disc, out of the archives in a checkout of QRX OS One:
#   extras.sh QRXOSONE SYS CACHE
# ReactOS programs (GPL), AROS m68k commands (APL), HippoPlayer (MIT) and QRX's own 68k test programs.
set -euo pipefail
q=$1 sys=$2 cache=$3
mkdir -p "$cache" "$sys/Windows" "$sys/Amiga/C" "$sys/Amiga/Examples" "$sys/Amiga/HippoPlayer"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT

if [ ! -s "$cache/win/calc.exe" ]; then
    mkdir -p "$cache/win"
    cat "$q"/upstream/reactos/0.4.15/ReactOS-*-x86-live.zip.part* > "$tmp/live.zip"
    unzip -oq "$tmp/live.zip" -d "$tmp/live"
    iso=$(find "$tmp/live" -name '*.iso' | head -1)
    isoinfo -f -i "$iso" > "$tmp/list"
    for f in notepad.exe winmine.exe sol.exe spider.exe cards.dll calc.exe; do
        p=$(grep -i "/system32/$f;\?1\?\$" "$tmp/list" | head -1)
        [ -n "$p" ] || { echo "extras.sh: $f is not on the ReactOS disc" >&2; exit 1; }
        isoinfo -i "$iso" -x "$p" > "$tmp/$f"
        mv "$tmp/$f" "$cache/win/$f"
    done
fi
cp "$cache"/win/* "$sys/Windows/"

if [ ! -s "$cache/amiga/Version" ]; then
    mkdir -p "$cache/amiga"
    xz -dc "$q"/upstream/aros-deadwood/m68k-build-*/aros-amiga-m68k-*.iso.xz > "$tmp/aros.iso"
    isoinfo -R -f -i "$tmp/aros.iso" > "$tmp/list"
    for f in Avail Date Dir Eval List Search Sort Type Version; do
        p=$(grep -i "^/C/$f\$" "$tmp/list" | head -1)
        [ -n "$p" ] || { echo "extras.sh: C/$f is not on the AROS disc" >&2; exit 1; }
        isoinfo -R -i "$tmp/aros.iso" -x "$p" > "$tmp/$f"
        mv "$tmp/$f" "$cache/amiga/$f"
    done
fi
cp "$cache"/amiga/* "$sys/Amiga/C/"

tar xzf "$q"/upstream/amiga-apps/HippoPlayer-*.tar.gz -C "$tmp"
h=$(find "$tmp" -maxdepth 1 -name 'HippoPlayer-*' -type d)
cp "$h/dist/HiP" "$h/dist/HippoPlayer.group" "$h/LICENSE.md" "$sys/Amiga/HippoPlayer/"
python3 "$(dirname "$0")/makemod.py" "$sys/Amiga/HippoPlayer/qrx-tune.mod"
for f in hello cpu clicks clicks2 clicks3 contask; do cp "$q/tools/qrxppc/os3-tests/$f" "$sys/Amiga/Examples/"; done
