#!/usr/bin/env bash
# Puts the built QRX OS One into the image creator (tools/gdicreator/resources/qrx). Run it after "make disc".
set -euo pipefail
cd "$(dirname "$0")/.."
: "${KOS_BASE:?source environ.sh of KallistiOS first}"
out=../tools/gdicreator/resources/qrx
mkdir -p "$out"; out=$(cd "$out" && pwd)
sh-elf-objcopy -O binary -R .stack ../build/qrxos/qrxos.elf "$out/1ST_READ.BIN"
"$KOS_BASE/utils/makeip/makeip" -f -g "QRX OS ONE" -c "HOMEBREW" "$out/IP.BIN" >/dev/null
python3 -I - ../dist/qrxos/sys "$out/sys.zip" <<'P'
import os, sys, zipfile
tree, out = sys.argv[1:]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for root, dirs, files in os.walk(tree):
        dirs.sort()
        for f in sorted(files):
            p = os.path.join(root, f)
            i = zipfile.ZipInfo(os.path.relpath(p, tree), (1980, 1, 1, 0, 0, 0))      # the same input, the same file
            i.compress_type, i.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
            z.writestr(i, open(p, "rb").read())
P
ls -l "$out"
