#!/usr/bin/env bash
# Fetches QuickJS, translates prelude.js and puts everything into NetSurf's
# sources: prepare.sh OUT NETSURF (called by build.sh)
# (c) 2026 Pascal Papara, GPL v2 (as NetSurf)
#
# KEEP_DEBUG=1: prelude.js with the numbers of its lines
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$1; dest=$2/content/handlers/javascript/quickjs
version=2025-09-13
sum=996c6b5018fc955ad4d06426d0e9cb713685a00c825aa5c0418bd53f7df8b0b4
src=$out/quickjs-$version

if [ ! -d "$src" ]; then
    tar=$out/quickjs-$version-2.tar.xz
    [ -f "$tar" ] || curl -fL -o "$tar" "https://bellard.org/quickjs/quickjs-$version-2.tar.xz"
    echo "$sum  $tar" | sha256sum -c -
    rm -rf "$src.new"; mkdir "$src.new"
    tar xJf "$tar" -C "$src.new" --strip-components=1
    patch -d "$src.new" -p1 <"$here/quickjs.patch"
    mv "$src.new" "$src"
fi

host=$out/js-host; mkdir -p "$host" "$dest"
if [ ! -x "$host/compile" ] || [ -n "$(find "$src" "$here" -maxdepth 1 \( -name '*.h' -o -name 'quickjs*.c' -o -name compile.c \) -newer "$host/compile")" ]; then
    echo "== QuickJS for this computer"
    # its byte code has the same form on every computer with small numbers first
    gcc -O1 -w -D_GNU_SOURCE -DCONFIG_VERSION="\"$version\"" "-I$src" "-I$here" -o "$host/compile" \
        "$here/compile.c" "$src"/{quickjs,libregexp,libunicode,cutils,dtoa}.c -lm -lpthread
fi
"$host/compile" "$here/prelude.js" "$host/prelude.h" prelude

# only what is different, so that make has little to do
for f in "$here"/{Makefile,ns_js.c,ns_js.h,ns_canvas.c,canvas.c,canvas.h,engine.c,engine.h,jit_sh4.c,jit_sh4.h} "$host/prelude.h" \
        "$src"/{quickjs,cutils,dtoa,libregexp,libunicode}.[ch] \
        "$src"/{list,libregexp-opcode,libunicode-table,quickjs-atom,quickjs-opcode}.h; do
    cmp -s "$f" "$dest/${f##*/}" || cp "$f" "$dest/"
done
