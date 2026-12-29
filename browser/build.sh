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
# uint32_t is "long" here. Much code reaches it as an int, which the compiler may
# then ignore: for (c of "abc") in QuickJS never ended.
export KOS_CFLAGS="$KOS_CFLAGS -fno-strict-aliasing"

[ -d "$ports" ] || git clone --depth 1 https://github.com/KallistiOS/kos-ports "$ports"
# One configuration of mbedTLS for the library and everything that includes its
# headers. The port installs another one than it builds with, and has no source
# of random numbers (see mbedtls_hardware_poll in dc/compat_dc.c).
conf=$out/mbedtls_config.h
sed -e 's|^//#define MBEDTLS_ENTROPY_HARDWARE_ALT|#define MBEDTLS_ENTROPY_HARDWARE_ALT|' \
    -e 's|^//#define MBEDTLS_SSL_OUT_CONTENT_LEN .*|#define MBEDTLS_SSL_OUT_CONTENT_LEN 4096|' \
    "$ports/mbedtls/files/mbedtls_config.h" >"$conf"
for port in zlib expat libjpeg libpng mbedtls curl; do
    [ -e "$out/.port2-$port" ] && continue
    make -C "$ports" "distclean-$port" || true
    make -C "$ports" "$port" mbedtls_CMAKE_ARGS="-DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF \
        -DMBEDTLS_FATAL_WARNINGS=OFF -DMBEDTLS_CONFIG_FILE=$conf"
    [ $port != mbedtls ] || cp "$conf" "$KOS_SYSROOT/include/mbedtls/mbedtls_config.h"
    touch "$out/.port2-$port"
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
    sed -i 's/^S_FRONTEND := gui.c /&main_dc.c compat_dc.c status_dc.c ui_dc.c jump_dc.c font_dc.c store_dc.c ads_dc.c yt_dc.c yt_net.c media.c sound_dc.c /' "$fb/Makefile"
    grep -q '^netsurf_main' "$fb/gui.c" && grep -q main_dc.c "$fb/Makefile"
    sed -i 's/^SURFACE_HANDLER_yes := surface.c ram.c/& surface_dc.c/' "$src/libnsfb/src/surface/Makefile"
    # no small pictures of the pages in the history, each takes 1.3 MB for a moment
    sed -i '/^bitmap_render(/,/^{/s/^{/{\n#ifdef __DREAMCAST__\n\treturn NSERROR_NOT_IMPLEMENTED;\n#endif/' "$fb/bitmap.c"
    grep -q NOT_IMPLEMENTED "$fb/bitmap.c" && grep -q surface_dc "$src/libnsfb/src/surface/Makefile"
    sed -i "s/^#define MINIMUM_MEMORY_CACHE_SIZE .*/#define MINIMUM_MEMORY_CACHE_SIZE (256 * 1024)/" "$src/netsurf/desktop/netsurf.c"
    touch "$src/.patched"
fi
cp "$here/dc/surface_dc.c" "$src/libnsfb/src/surface/"
cp "$here/dc/main_dc.c" "$here/dc/compat_dc.c" "$here/dc/status_dc.c" "$here/dc/ui_dc.c" "$here/dc/jump_dc.c" "$here/dc/font_dc.c" "$here/dc/store_dc.c" "$here/dc/ads_dc.c" \
    "$here/dc/yt_dc.c" "$here/dc/yt_net.c" "$here/dc/media.c" "$here/dc/sound_dc.c" "$src/netsurf/frontends/framebuffer/"
cp "$here/netsurf.config" "$src/netsurf/Makefile.config"

echo "== JavaScript"
"$here/js/prepare.sh" "$out" "$src/netsurf"

echo "== decoders of FFmpeg"
OUT=$out "$here/ffmpeg.sh"
codec=$out/codec
printf 'LDFLAGS += -L%s/libavcodec -L%s/libavutil -lavcodec -lavutil -lm -Wl,--wrap=syscall_gdrom_dma_check\n' "$codec" "$codec" >>"$src/netsurf/Makefile.config"
if [ -n "${ALIGN:-}" ]; then     # see align.sh
    kos-cc $KOS_CFLAGS -c "$here/dc/align_dc.c" -o "$out/align_dc.o"
    printf 'LDFLAGS += %s' "$out/align_dc.o" >>"$src/netsurf/Makefile.config"
    for f in $ALIGN_WRAP; do printf ' -Wl,--wrap=%s' "$f"; done >>"$src/netsurf/Makefile.config"
    echo >>"$src/netsurf/Makefile.config"
fi

inst=$src/inst-framebuffer
export PKG_CONFIG_PATH=$inst/lib/pkgconfig
export PKG_CONFIG_LIBDIR=$KOS_SYSROOT/lib/pkgconfig
export PATH=$PATH:$inst/bin
# int32_t is "long" here, NetSurf mixes it with int; both have 32 bits
export KOS_CFLAGS="$KOS_CFLAGS -Wno-error=incompatible-pointer-types -I$here/dc/include -idirafter $codec -idirafter $(ls -d "$codec"/ffmpeg-*/)"
args=(${MAKE_ARGS:-} -j"$jobs" HOST=sh-elf BUILD=x86_64-linux-gnu TARGET=framebuffer CC=kos-cc AR=kos-ar BUILD_CC=gcc Q=@)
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
