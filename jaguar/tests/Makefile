# The emulator on a PC, see host.c:  make -C jaguar/tests
# make -C jaguar/tests sh4: the same as a program for the SH-4 with the recompilers, for qemu-sh4; and jit, which compares them with the interpreters
Y := ../../engine/yabause/c68k
O := ../../build/jaguar/host
CC := gcc
F := -std=gnu11 -O2 -fno-strict-aliasing -g -Wall -Wno-parentheses -Wno-unused -I../sys -I$(O) $(X)
C := -std=gnu11 -O2 -fno-strict-aliasing -g -w -DC68K_JAGUAR -I../sys -I$(O) $(X)
OBJ := $(addprefix $(O)/,$(addsuffix .o,machine bus risc blitter op cd state host cpu c68k c68kexec))
vpath %.c ../sys . $(Y)
$(O)/host: $(OBJ)
	$(CC) $(X) -o $@ $(OBJ) -lm
$(O)/c68k_ini.inc: $(Y)/gen68k.c $(Y)/gen68k.inc
	mkdir -p $(O)
	$(CC) -w -DC68K_GEN -DC68K_FIXED -I$(Y)/.. -o $(O)/gen68k $(Y)/gen68k.c $(Y)/c68k.c $(Y)/c68kexec.c
	cd $(O) && ./gen68k >/dev/null
$(O)/cpu.o $(O)/c68k.o $(O)/c68kexec.o: F := $(C)
$(O)/%.o: %.c Makefile $(O)/c68k_ini.inc $(wildcard ../sys/*.h $(Y)/*.inc $(Y)/*.h)
	$(CC) $(F) -c $< -o $@

$(O)/flags68: $(addprefix $(O)/,flags68.o cpu.o c68k.o c68kexec.o)
	$(CC) $(X) -o $@ $^
flags68: $(O)/flags68          # the interpreter of the 68000 against a plain model
	$(O)/flags68
.PHONY: flags68

J := ../../build/jaguar/sh4
SF := -std=gnu11 -O2 -g -fno-strict-aliasing -m4 -ml -static -DJIT -DJIT68 -DC68K_JAGUAR -I../sys -I$(O) -w $(X)
SOBJ := $(addprefix $(J)/,$(addsuffix .o,machine bus risc blitter op cd state host cpu c68k c68kexec rjit rjit_asm m68kjit m68kjit_asm))
sh4: $(J)/host $(J)/jit $(J)/jit68
$(J)/host: $(SOBJ)
	sh4-linux-gnu-gcc $(SF) -o $@ $(SOBJ) -lm
$(J)/jit: $(J)/jit.o $(J)/risc.o $(J)/rjit.o $(J)/rjit_asm.o
	sh4-linux-gnu-gcc $(SF) -o $@ $^
$(J)/jit68: $(addprefix $(J)/,jit68.o cpu.o c68k.o c68kexec.o m68kjit.o m68kjit_asm.o)
	sh4-linux-gnu-gcc $(SF) -o $@ $^
$(J)/%.o: %.c Makefile $(O)/c68k_ini.inc $(wildcard ../sys/*.h $(Y)/*.inc $(Y)/*.h)
	@mkdir -p $(J)
	sh4-linux-gnu-gcc $(SF) -c $< -o $@
$(J)/%.o: ../sys/%.S Makefile ../sys/rjit.h ../sys/m68kjit.h
	@mkdir -p $(J)
	sh4-linux-gnu-gcc $(SF) -c $< -o $@
.PHONY: sh4
