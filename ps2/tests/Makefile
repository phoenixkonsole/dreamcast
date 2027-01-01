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
.PHONY: all sh4
-include $(wildcard $(O)/pc/*.d)
