#!/usr/bin/env bash
# Builds NetSurf and its libraries for the Dreamcast.
# (c) 2026 Pascal Papara, GPL v2 (as NetSurf)
#
#   scripts/setup-toolchain.sh          # once: compiler and KallistiOS
#   browser/build.sh                    # -> build/browser/netsurf.elf
#
# KOS_DIR: KallistiOS, KOS_PORTS: checkout of kos-ports (both have defaults)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${OUT:-$here/../build/browser}
mkdir -p "$out"; out=$(cd "$out" && pwd)
KOS_DIR=${KOS_DIR:-$HOME/kallistios}
ports=${KOS_PORTS:-$HOME/kos-ports}
jobs=${JOBS:-$(nproc)}
version=3.11
sum=4dea880ff3c2f698bfd62c982b259340f9abcd7f67e6c8eb2b32c61f71644b7b

export KOS_PORTS=$ports
set +u; . "$KOS_DIR/environ.sh"; set -u
export KOS_PORTS=$ports

[ -d "$ports" ] || git clone --depth 1 https://github.com/KallistiOS/kos-ports "$ports"
for port in zlib libjpeg libpng mbedtls curl; do
    [ -e "$out/.port-$port" ] || { make -C "$ports" "$port"; touch "$out/.port-$port"; }
done

src=$out/netsurf-all-$version
if [ ! -e "$src/.patched" ]; then
    tgz=$out/netsurf-all-$version.tar.gz
    [ -f "$tgz" ] || curl -fL -o "$tgz" \
        "https://download.netsurf-browser.org/netsurf/releases/source-full/netsurf-all-$version.tar.gz"
    echo "$sum  $tgz" | sha256sum -c -
    rm -rf "$src"
    tar xzf "$tgz" -C "$out"
    for p in "$here"/patches/*.patch; do
        [ -e "$p" ] && patch -d "$src" -p1 <"$p"
    done
    # KallistiOS has no mmap, no *at functions and no working scandir
    sed -i '$d' "$src/netsurf/utils/config.h"       # the closing #endif
    cat >>"$src/netsurf/utils/config.h" <<'H'
#ifdef __DREAMCAST__
#undef HAVE_MMAP
#undef WITH_MMAP
#undef HAVE_DIRFD
#undef HAVE_UNLINKAT
#undef HAVE_FSTATAT
#undef HAVE_SCANDIR
#undef HAVE_SIGPIPE
#undef HAVE_REALPATH
char *realpath(const char *path, char *resolved_path);
#ifndef NO_IPV6
#define NO_IPV6
#endif
#endif
#endif
H
    fb=$src/netsurf/frontends/framebuffer
    sed -i 's/^main(int argc, char\*\* argv)/netsurf_main(int argc, char** argv)/' "$fb/gui.c"
    sed -i 's/^S_FRONTEND := gui.c /&main_dc.c /' "$fb/Makefile"
    grep -q '^netsurf_main' "$fb/gui.c" && grep -q main_dc.c "$fb/Makefile"
    touch "$src/.patched"
fi
cp "$here/dc/surface_dc.c" "$src/libnsfb/src/surface/ram.c"
cp "$here/dc/main_dc.c" "$src/netsurf/frontends/framebuffer/"
cp "$here/netsurf.config" "$src/netsurf/Makefile.config"

inst=$src/inst-framebuffer
export PKG_CONFIG_PATH=$inst/lib/pkgconfig
export PKG_CONFIG_LIBDIR=$KOS_SYSROOT/lib/pkgconfig
export PATH=$PATH:$inst/bin
args=(-j"$jobs" HOST=sh-elf BUILD=x86_64-linux-gnu TARGET=framebuffer CC=kos-cc AR=kos-ar BUILD_CC=gcc Q=@)
libs="buildsystem libnslog libwapcaplet libparserutils libcss libhubbub libdom libnsbmp libnsgif libnsutils
      libutf8proc libnspsl libsvgtiny libnsfb"
mkdir -p "$inst/include" "$inst/lib" "$inst/bin"
for lib in $libs; do
    echo "== $lib"
    make -C "$src/$lib" install "${args[@]}" NSSHARED="$src/buildsystem" PREFIX="$inst" DESTDIR= \
        COMPONENT_TYPE=lib-static WARNFLAGS='-Wall -W -Wno-error'
done
echo "== netsurf"
make -C "$src/netsurf" "${args[@]}" PREFIX=/cd NETSURF_FRAMEBUFFER_RESOURCES=/cd/res/
cp "$src/netsurf/nsfb" "$out/netsurf.elf"
sh-elf-size "$out/netsurf.elf"
