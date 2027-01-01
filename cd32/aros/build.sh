#!/bin/sh
# build.sh FOLDER: builds the two halves of the free Kickstart from the source code of AROS and puts them into the resources of the creator.
# FOLDER gets the source code and the build, about 3 GB. Needs git, gcc, bison, flex, autoconf, automake, gawk, netpbm, python3-mako and libpng-dev.
set -e
here=$(cd "$(dirname "$0")" && pwd); rev=348e1cf7d78486974e13997af1060b643fc8c777
mkdir -p "$1/b"; cd "$1"
if [ ! -d AROS ]; then
    git init -q AROS; cd AROS; git remote add origin https://github.com/aros-development-team/AROS
    git fetch -q --depth 1 origin $rev; git checkout -q FETCH_HEAD; git submodule update -q --init --depth 1; git apply "$here/aros.diff"; cd ..
fi
cd b
[ -f config.status ] || ../AROS/configure --target=amiga-m68k --with-optimization=-Os
make -j"$(nproc)" kernel-link-amiga-m68k
for part in rom:ROM ext:EXT; do
    cp bin/amiga-m68k/gen/boot/aros-amiga-m68k-${part%:*}.bin "$here/../../tools/gdicreator/resources/cd32/AROS.${part#*:}"
done
