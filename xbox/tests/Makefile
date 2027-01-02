# Tests of the recompiler and of the interpreter.       make -C xbox/tests fuzz jit
O := ../../build/xbox
F := -std=gnu11 -O2 -g -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused
fuzz: $(O)/fuzz
$(O)/fuzz: Makefile fuzz.c gen.h ../sys/x86.c ../sys/x.h
	@mkdir -p $(O)
	i686-linux-gnu-gcc $(F) -msse2 -mfpmath=sse -fno-pic -no-pie -DFLAT -static -o $@ fuzz.c ../sys/x86.c -lm
.PHONY: fuzz
SH := -std=gnu11 -O2 -g -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused
jit: $(O)/jit-sh4
$(O)/jit-sh4: $(addprefix $(O)/sh4/,jittest.o jit.o jit_asm.o x86.o)
	sh4-linux-gnu-gcc -static -Wl,-Ttext-segment=0x20000000 -o $@ $^ -lm
$(O)/sh4/jittest.o: jit.c gen.h platform.h ../sys/x.h ../sys/jit.h Makefile
	@mkdir -p $(O)/sh4
	sh4-linux-gnu-gcc $(SH) -c $< -o $@
$(O)/sh4/%.o: ../sys/%.c ../sys/x.h ../sys/jit.h ../sys/jit_fpu.h ../sys/jit_simd.h ../sys/native.h Makefile
	@mkdir -p $(O)/sh4
	sh4-linux-gnu-gcc $(SH) -c $< -o $@
$(O)/sh4/%.o: ../sys/%.S ../sys/jit.h Makefile
	@mkdir -p $(O)/sh4
	sh4-linux-gnu-gcc -c $< -o $@
.PHONY: jit
vsh: $(O)/vsh-sh4
$(O)/vsh-sh4: vsh.c ../sys/vsh.c ../sys/vshjit.c ../sys/vsh.h ../sys/nv2a.h ../sys/x.h Makefile
	@mkdir -p $(O)
	sh4-linux-gnu-gcc $(SH) -static -o $@ vsh.c ../sys/vsh.c ../sys/vshjit.c -lm
.PHONY: vsh
