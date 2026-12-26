#!/bin/sh
# Gets the source code of Cro-Mag Rally at the version the port is made for and applies the patch.
set -e
cd "$(dirname "$0")"
REV=370fc175466d6ced3612afb7b171c958cb6b76e1
URL=${CROMAG_SOURCE:-https://github.com/jorio/CroMagRally}
OUT=${1:-../build/cromag/upstream}
if [ ! -d "$OUT/.git" ]; then
    rm -rf "$OUT"; mkdir -p "$OUT"
    git -C "$OUT" init -q
    git -C "$OUT" fetch -q --depth 1 "$URL" "$REV"
fi
git -C "$OUT" checkout -q -f "$REV" 2>/dev/null || { git -C "$OUT" fetch -q --depth 1 "$URL" "$REV"; git -C "$OUT" checkout -q -f "$REV"; }
git -C "$OUT" apply "$(pwd)/patches/cromag.patch"
touch "$OUT/.patched"
