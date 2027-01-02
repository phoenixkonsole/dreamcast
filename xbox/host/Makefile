O := ../../build/xbox
F := -std=gnu11 -O2 -g -Wall -Wno-misleading-indentation -DHOST -MMD
CORE := krnl fs hw usb apu nv2a gpu vsh vshjit x86
$(O)/host: $(addprefix $(O)/pc/,$(addsuffix .o,$(CORE) host))
	$(CC) -o $@ $^ -lm
$(O)/pc/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -DFLAT -c $< -o $@
$(O)/pc/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -DFLAT -c $< -o $@
# The same with the recompiler, for an SH-4:        make -C xbox/host sh4; qemu-sh4 -B 0x100000000 build/xbox/host-sh4 GAME.xiso
SH := $(addprefix $(O)/shhost/,$(addsuffix .o,$(CORE) jit jit_asm host))
sh4: $(O)/host-sh4
$(O)/host-sh4: $(SH)
	sh4-linux-gnu-gcc -static -Wl,-Ttext-segment=0x20000000 -o $@ $^ -lm
$(O)/shhost/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc $(F) -fno-strict-aliasing -c $< -o $@
$(O)/shhost/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc $(F) -fno-strict-aliasing -c $< -o $@
$(O)/shhost/%.o: ../sys/%.S ../sys/jit.h Makefile
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc -c $< -o $@
.PHONY: sh4
-include $(wildcard $(O)/shhost/*.d)
-include $(wildcard $(O)/pc/*.d)
