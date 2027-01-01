# The emulator on a PC, see host.c:                       make -C psp/tests
# The same with the recompiler, under qemu-sh4:           make -C psp/tests sh4
# The packer for pages that are put aside:                 make -C psp/tests words
O := ../../build/psp
CORE := native cpu kernel hle io loader ge quake own lua sound_hle
F := -DFONTS='"$(abspath ../../tools/gdicreator/resources/psp/FONT)"' -std=gnu11 -O2 -g -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-parentheses -Wno-format-truncation -Wno-int-to-pointer-cast -MMD -MP
all: $(O)/host
$(O)/host: $(addprefix $(O)/pc/,$(addsuffix .o,$(CORE) host))
	$(CC) -o $@ $^ -lm
$(O)/pc/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -c $< -o $@
$(O)/pc/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -c $< -o $@
words: $(O)/words
	$(O)/words
$(O)/words: words.c ../sys/words.h
	$(CC) -O2 -Wall -o $@ $<
SH := $(addprefix $(O)/sh4/,$(addsuffix .o,$(CORE) jit jit_asm))
sh4: $(O)/host-sh4 $(O)/jit-sh4
$(O)/host-sh4: $(SH) $(O)/sh4/host.o
	sh4-linux-gnu-gcc -static -o $@ $^ -lm
$(O)/jit-sh4: $(SH) $(O)/sh4/jittest.o
	sh4-linux-gnu-gcc -static -o $@ $^ -lm
$(O)/sh4/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc $(F) -DJIT -c $< -o $@
$(O)/sh4/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc $(F) -DJIT -c $< -o $@
$(O)/sh4/%.o: ../sys/%.S Makefile ../sys/jit.h
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc -c $< -o $@
.PHONY: all sh4
-include $(wildcard $(O)/sh4/*.d $(O)/pc/*.d)
