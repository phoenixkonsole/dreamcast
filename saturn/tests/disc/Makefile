# The test disc, a Saturn program of our own:  make -C saturn/tests/disc   (needs gcc-sh-elf, genisoimage)
O := ../../../build/saturn/disc
CC := /usr/bin/sh-elf-gcc -m2 -mb
$(O)/test.cue: $(O)/0.BIN mkdisc.py
	python3 mkdisc.py $(O) $< $@
$(O)/0.BIN: crt.s test.c test.ld $(O)/font.h
	$(CC) -O2 -w -ffreestanding -fno-builtin -nostdlib -I$(O) -Wl,-T,test.ld -o $(O)/test.elf crt.s test.c -lgcc
	/usr/bin/sh-elf-objcopy -O binary $(O)/test.elf $@
$(O)/font.h: mkdisc.py
	mkdir -p $(O) && python3 mkdisc.py font > $@
