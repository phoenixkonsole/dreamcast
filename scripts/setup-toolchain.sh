#!/usr/bin/env bash
# Builds the Dreamcast toolchain (SH-4 GCC via KallistiOS kos-chain), KallistiOS
# itself, and the host tools pvrtex / wav2adpcm used by the converter.
#
#   scripts/setup-toolchain.sh [KOS_DIR] [TOOLCHAIN_PREFIX]
#
# Needs: git, make, gcc/g++, bison, flex, texinfo, libgmp/mpfr/mpc-dev, libelf-dev,
# libpng-dev, libjpeg-dev, python3.
set -euo pipefail

KOS_DIR=${1:-$HOME/kallistios}
PREFIX=${2:-/opt/toolchains/dc}
JOBS=${JOBS:-$(nproc)}

if [ ! -d "$KOS_DIR/.git" ]; then
    git clone --depth 1 https://github.com/KallistiOS/KallistiOS "$KOS_DIR"
fi

cd "$KOS_DIR/utils/kos-chain"
cp Makefile.dreamcast.cfg Makefile.cfg
sed -i "s|^toolchain_path=.*|toolchain_path=$PREFIX/sh-elf|; \
        s|^makejobs=.*|makejobs=$JOBS|; \
        s|^enable_objc=1|enable_objc=0|; s|^enable_objcpp=1|enable_objcpp=0|" Makefile.cfg
mkdir -p "$PREFIX"
make

cd "$KOS_DIR"
[ -f environ.sh ] || cp doc/environ.sh.sample environ.sh
sed -i "s|^export KOS_BASE=.*|export KOS_BASE=\"$KOS_DIR\"|" environ.sh
# shellcheck disable=SC1091
set +u     # environ.sh tests variables that are not set
source environ.sh
set -u
make -j"$JOBS"

make -C utils/bin2c
make -C utils/pvrtex -j"$JOBS"
make -C utils/wav2adpcm

echo
echo "Fertig. Vor dem Bauen: source $KOS_DIR/environ.sh"
