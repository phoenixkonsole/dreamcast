# dis.sh GAME FRAME LOW HIGH
cd $LAB; DUMP=$2 timeout 90 ./hostdump discs/conv/$1 $(($2+2)) hx/q.ppm -keys "$(bash keys.sh $1)" >/dev/null 2>&1
/opt/toolchains/dc/sh-elf/bin/sh-elf-objdump -D -b binary -m sh2 -EB --adjust-vma=0x06000000 --start-address=0x$3 --stop-address=0x$4 hx/hw.bin | grep -P "^\s+60" | sed 's/\t[0-9a-f ]*\t/ /' | tr '\t' ' '
