# The emulator on a PC, see host.c:                 make -C nds/tests
# The same with the recompiler, under qemu-sh4:     make -C nds/tests sh4
O := ../../build/nds
CORE := arm mem quiet bios nds gpu gx sound disk
F := -std=gnu11 -O2 -g -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-parentheses -Wno-unused-function -MMD -MP
all: $(O)/host
$(O)/host: $(addprefix $(O)/pc/,$(addsuffix .o,$(CORE) host))
	$(CC) -o $@ $^ -lm
$(O)/pc/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -c $< -o $@
$(O)/pc/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -c $< -o $@
S := $(O)/sh4
SHCC := sh4-linux-gnu-gcc
# below 0x50000000 lies the memory of the DS
SL := -static -Wl,-Ttext-segment=0x50000000 -lm
sh4: $(O)/host-sh4 $(O)/jit-sh4
$(O)/host-sh4: $(addprefix $(S)/,$(addsuffix .o,$(CORE) jit jit_asm hle host))
	$(SHCC) -o $@ $^ $(SL)
$(O)/jit-sh4: $(addprefix $(S)/,$(addsuffix .o,$(CORE) jit jit_asm hle jittest))
	$(SHCC) -o $@ $^ $(SL)
$(S)/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(SHCC) $(F) -DJIT -c $< -o $@
$(S)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(SHCC) $(F) -DJIT -c $< -o $@
$(S)/%.o: ../sys/%.S Makefile ../sys/jit.h
	$(SHCC) -c $< -o $@
.PHONY: all sh4
-include $(wildcard $(O)/pc/*.d) $(wildcard $(S)/*.d)
