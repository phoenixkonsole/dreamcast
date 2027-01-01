# Tests of the recompiler and of the interpreter.       make -C xbox/tests fuzz jit
O := ../../build/xbox
F := -std=gnu11 -O2 -g -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused
fuzz: $(O)/fuzz
$(O)/fuzz: Makefile fuzz.c gen.h ../sys/x86.c ../sys/x.h
	@mkdir -p $(O)
	i686-linux-gnu-gcc $(F) -msse2 -mfpmath=sse -fno-pic -no-pie -DFLAT -static -o $@ fuzz.c ../sys/x86.c -lm
.PHONY: fuzz
