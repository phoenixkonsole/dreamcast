# The reference version for the PC: make -C neogeo/tests, then build/neogeo/host
B := ../../build/neogeo
Y := ../../engine/yabause
F := -O2 -g -w -std=gnu11 -DHAVE_STDINT_H -DC68K_NEOGEO -I../sys -I$(Y) -I$(B)
SRC := ../sys/mem.c ../sys/bios.c ../sys/cd.c ../sys/cart.c ../sys/z80.c ../sys/ym2610.c ../sys/draw.c host.c
all: $(B)/host
$(B)/host: $(patsubst %.c,$(B)/h/%.o,$(notdir $(SRC))) $(B)/h/c68k.o $(B)/h/c68kexec.o
	cc -o $@ $^ -lm
$(B)/h/%.o: ../sys/%.c ../sys/neo.h ../sys/draw.h ../sys/bios_code.h
	@mkdir -p $(B)/h
	cc $(F) -c $< -o $@
$(B)/h/host.o: host.c ../sys/neo.h ../sys/draw.h
	@mkdir -p $(B)/h
	cc $(F) -c $< -o $@
$(B)/h/%.o: $(Y)/c68k/%.c $(B)/c68k_ini.inc $(Y)/c68k/c68kmac.inc
	@mkdir -p $(B)/h
	cc $(F) -c $< -o $@
$(B)/c68k_ini.inc: $(Y)/c68k/gen68k.c $(Y)/c68k/gen68k.inc
	@mkdir -p $(B)
	cc -w -DC68K_GEN -DC68K_FIXED -I$(Y) -o $(B)/gen68k $(Y)/c68k/gen68k.c $(Y)/c68k/c68k.c $(Y)/c68k/c68kexec.c
	cd $(B) && ./gen68k >/dev/null
.PHONY: all
parts: $(B)/c68k_ini.inc
	sed -n '/^static const struct .* piece/,/^#define SY/{/^#define SY/!p}' ../sys/video.c > $(B)/parts.inc
	cc $(F) -I$(B) -o $(B)/parts parts.c ../sys/draw.c && $(B)/parts
.PHONY: parts
