# The machine on a PC: host (interpreter), host-sh4 (the recompiler, for qemu-sh4), jit-sh4 (random programs, recompiler against interpreter)
OUT := ../../build/gamecube
SRC := ../sys/cpu.c ../sys/mem.c ../sys/hw.c ../sys/gx.c ../sys/tex.c ../sys/dsp.c ../sys/sd.c ../sys/font.c ../sys/native.c
W := -Wall -Wno-parentheses -Wno-misleading-indentation -Wno-implicit-fallthrough -Wno-unused-variable -Wno-unused-function -fno-strict-aliasing
all: $(OUT)/host $(OUT)/font
$(OUT)/host: host.c $(SRC) $(wildcard ../sys/*.h) Makefile
	@mkdir -p $(OUT)
	gcc -O2 -g $(W) -I../sys -o $@ host.c $(SRC) -lm
$(OUT)/font: font.c ../sys/font.c ../sys/gc.h
	@mkdir -p $(OUT)
	gcc -O2 -g $(W) -o $@ font.c ../sys/font.c
SH4 := sh4-linux-gnu-gcc -static -O2 -g $(W) -m4 -DJIT -I../sys
sh4: $(OUT)/host-sh4 $(OUT)/jit-sh4
$(OUT)/host-sh4: host.c $(SRC) ../sys/jit.c ../sys/jit_asm.S $(wildcard ../sys/*.h) Makefile
	$(SH4) -o $@ host.c $(SRC) ../sys/jit.c ../sys/jit_asm.S -lm
$(OUT)/jit-sh4: jit.c $(SRC) ../sys/jit.c ../sys/jit_asm.S $(wildcard ../sys/*.h) Makefile
	$(SH4) -DCHECK -o $@ jit.c $(SRC) ../sys/jit.c ../sys/jit_asm.S -lm
natives: $(OUT)/natives                             # for ../tools/natives.py
$(OUT)/natives: natives.c $(SRC) $(wildcard ../sys/*.h) Makefile
	@mkdir -p $(OUT)
	gcc -O2 $(W) -I../sys -o $@ natives.c $(SRC) -lm
.PHONY: all sh4 natives
