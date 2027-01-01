# The emulator on a PC, see host.c:                 make -C ps2/tests
# The same with the recompiler, under qemu-sh4:     make -C ps2/tests sh4
O := ../../build/ps2
CORE := ee machine kernel iop gs vif vu ipu
F := -std=gnu11 -O2 -g -fno-strict-aliasing -Wall -Wno-misleading-indentation -MMD -MP $(EXTRA)
all: $(O)/host
$(O)/host: $(addprefix $(O)/pc/,$(addsuffix .o,$(CORE) host))
	$(CC) -o $@ $^ -lm
$(O)/pc/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -c $< -o $@
$(O)/pc/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -c $< -o $@
SH := sh4-linux-gnu-gcc
SHO := $(O)/sh4
SHF := $(F) -DJIT -ffp-contract=off -static -Wl,-Ttext-segment=0x60000000
sh4: $(SHO)/host $(SHO)/jit $(SHO)/vu
$(SHO)/host: $(addprefix $(SHO)/,$(addsuffix .o,$(CORE) jit jit_asm vujit sh host))
	$(SH) $(SHF) -o $@ $^ -lm
$(SHO)/jit: $(addprefix $(SHO)/,$(addsuffix .o,ee jit jit_asm vu sh test))
	$(SH) $(SHF) -o $@ $^ -lm
$(SHO)/vu: $(addprefix $(SHO)/,$(addsuffix .o,vu vujit jit_asm vutest))
	$(SH) $(SHF) -o $@ $^ -lm
$(SHO)/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(SH) $(SHF) -c $< -o $@
$(SHO)/%.o: ../sys/%.S ../sys/jit.h
	@mkdir -p $(dir $@)
	$(SH) -c $< -o $@
$(SHO)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(SH) $(SHF) -c $< -o $@
.PHONY: all sh4
-include $(wildcard $(SHO)/*.d)
-include $(wildcard $(O)/pc/*.d)
