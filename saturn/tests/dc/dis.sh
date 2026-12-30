# dis.sh GAME FRAME LOW HIGH : a piece of the program, from the version for the PC. The memory is kept in hx/GAME-FRAME.bin
cd $LAB; b=hx/$1-$2.bin; [ -f $b ] || timeout 110 ./hostr discs/conv/$1 $2 -dump $b -keys "$(bash keys.sh $1)" >/dev/null 2>&1
/opt/toolchains/dc/sh-elf/bin/sh-elf-objdump -D -b binary -m sh2 -EB --adjust-vma=0x06000000 --start-address=0x$3 --stop-address=0x$4 $b | grep -P "^\s+60" | sed 's/\t[0-9a-f ]*\t/ /' | tr '\t' ' '
