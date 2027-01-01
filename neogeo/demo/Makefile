# Sea Patrol, a small game of our own for the tests: make -C neogeo/demo gives build/neogeo/demo/SeaPatrol.neo
B := ../../build/neogeo/demo
X := m68k-linux-gnu-
all: $(B)/SeaPatrol.neo
$(B)/gfx.h: make.py ../sys/bios.c
	@mkdir -p $(B)
	python3 make.py pictures $(B) ../sys/bios.c
$(B)/game.elf: start.S game.c game.ld $(B)/gfx.h
	$(X)gcc -m68000 -Os -std=gnu11 -Wall -ffreestanding -fno-builtin -fno-pic -no-pie -fomit-frame-pointer -fno-tree-loop-distribute-patterns -nostdlib -static -Wl,--build-id=none,-z,noexecstack -I$(B) -T game.ld -o $@ start.S game.c
$(B)/game.bin: $(B)/game.elf
	$(X)objcopy -O binary -j .text $< $@
$(B)/sound.bin: sound.s
	@mkdir -p $(B)
	sdasz80 -o $(B)/sound.rel sound.s && sdldz80 -i $(B)/sound.ihx $(B)/sound.rel && $(X)objcopy -I ihex -O binary $(B)/sound.ihx $@
$(B)/SeaPatrol.neo: $(B)/game.bin $(B)/sound.bin make.py
	python3 make.py cartridge $(B)
.PHONY: all
