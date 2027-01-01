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
# Many strips in one go (corner.S), under qemu-sh4, which has ftrv only when doubles are on:  make -C psp/tests strips
strips: $(O)/strips
	qemu-sh4 $(O)/strips
$(O)/strips: strips.c ../sys/corner.S Makefile
	@mkdir -p $(O)/sh4; sed -e 's/^\(.*[^A-Za-z]\)_\(corners\|strips\)_/\1\2_/' -e 's/ftrv.*/mov.l r1,@-r15; mov \#8,r1; shll16 r1; lds r1,fpscr; ftrv xmtrx,fv0; mov \#0,r1; lds r1,fpscr; mov.l @r15+,r1/' ../sys/corner.S > $(O)/sh4/corner_.S
	sh4-linux-gnu-gcc -static -O1 -ffp-contract=off -Wall -Wno-overflow -o $@ strips.c $(O)/sh4/corner_.S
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
.PHONY: all sh4 strips
-include $(wildcard $(O)/sh4/*.d $(O)/pc/*.d)
