# The version for the PC: make -C megadrive/tests, then build/megadrive/host GAME -n 600 -s 300 -o picture
OUT := ../../build/megadrive
GEN := $(OUT)/gen
OBJ := $(OUT)/host-obj
Y   := ../../engine/yabause
SRC := $(filter-out dc_%,$(notdir $(wildcard ../sys/*.c)))
FLAGS := -O2 -g -std=gnu11 -Wall -Wno-parentheses -Wno-unused -Wno-misleading-indentation -I../sys -I$(GEN) $(EXTRA)
vpath %.c ../sys ../../saturn/sys
$(OUT)/host: $(addprefix $(OBJ)/,$(SRC:.c=.o) host.o disc.o pack.o)
	$(CC) $(EXTRA) -o $@ $^ -lm
$(OBJ)/%.o: %.c $(wildcard ../sys/*.h) $(GEN)/c68k_ini.inc
	@mkdir -p $(OBJ)
	$(CC) $(FLAGS) $(if $(filter m68k.o,$(@F)),-w) -c $< -o $@
$(GEN)/c68k_ini.inc:
	mkdir -p $(GEN)
	cc -w -DC68K_GEN -I$(Y) -o $(GEN)/gen68k $(Y)/c68k/gen68k.c $(Y)/c68k/c68k.c $(Y)/c68k/c68kexec.c
	cd $(GEN) && ./gen68k >/dev/null
	python3 c68kfix.py $(GEN)/c68k_opE.inc
# the recompiler of the 68000 against the interpreter, on a pretended SH-4: needs gcc-sh4-linux-gnu and qemu-user
$(OUT)/jit68: jit68.c ../sys/m68k.c ../sys/m68kjit.c ../sys/m68kjit_asm.S $(wildcard ../sys/*.h ../sys/*.inc) $(GEN)/c68k_ini.inc
	sed 's/\b_\(m68\|md_\)/\1/g' ../sys/m68kjit_asm.S > $(OUT)/jit68.S     # Linux writes names without the line in front
	sh4-linux-gnu-gcc -static -O2 -w -DM68K_JIT -I../sys -I$(GEN) -o $@ jit68.c ../sys/m68k.c ../sys/m68kjit.c $(OUT)/jit68.S
jit-test: $(addprefix jit-from-,0 1000 2000 3000)
jit-from-%: $(OUT)/jit68
	qemu-sh4 $(OUT)/jit68 $* 1000
.PHONY: jit-test
$(OUT)/z80test: z80test.c ../sys/z80.c ../sys/z80.h
	$(CC) -O2 -w -I../sys -o $@ $<
z80-test: $(OUT)/z80test
	$(OUT)/z80test 0 100000
# and the one of the SH-2
$(OUT)/jitsh2: jitsh2.c ../sys/sh2.c ../sys/sh2spin.c ../sys/sh2jit.c ../sys/sh2jit_asm.S ../sys/sh2.h ../sys/sh2jit.h
	sed -e 's/\b_\(sh2_\|mars_comm\)/\1/g' -e 's/_\\\(name\|to\)/\\\1/g' ../sys/sh2jit_asm.S > $(OUT)/jitsh2.S
	sh4-linux-gnu-gcc -static -O2 -g -w -DSH2_JIT -I../sys -o $@ jitsh2.c ../sys/sh2.c ../sys/sh2spin.c ../sys/sh2jit.c $(OUT)/jitsh2.S
sh2-test: $(addprefix sh2-from-,0 5000 10000 15000)
sh2-from-%: $(OUT)/jitsh2
	qemu-sh4 $(OUT)/jitsh2 $* 5000
.PHONY: sh2-test
# the whole machine for the SH-4 with the recompiler of the SH-2, for qemu-sh4. EXTRA=-DSH2_HIST tells what the recompiler could not do itself
$(OUT)/host-sh4: $(addprefix ../sys/,$(SRC)) host.c disc.c $(wildcard ../sys/*.h) $(OUT)/jitsh2 $(OUT)/jit68 $(GEN)/c68k_ini.inc
	sh4-linux-gnu-gcc -static $(FLAGS) -w -DSH2_JIT $(if $(NOJIT68),,-DM68K_JIT $(OUT)/jit68.S) -o $@ $(addprefix ../sys/,$(SRC)) host.c disc.c ../../saturn/sys/pack.c $(OUT)/jitsh2.S -lm
