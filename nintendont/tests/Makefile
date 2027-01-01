# The emulator on a PC, see host.c:                 make -C nintendont/tests
# The same with the recompiler, under qemu-sh4:     make -C nintendont/tests sh4
O := ../../build/nintendont
CORE := cpu interp mem unpack rsp rspknown rdp hle gfx alist
F := -std=gnu11 -O2 -g -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -MMD -MP
all: $(O)/host
$(O)/host: $(addprefix $(O)/pc/,$(addsuffix .o,$(CORE) host))
	$(CC) -o $@ $^ -lm
$(O)/pc/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -DPLAIN -c $< -o $@
$(O)/pc/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) $(F) -DPLAIN -c $< -o $@
SH := $(addprefix $(O)/sh4$(X)/,$(addsuffix .o,$(CORE) alistf alistf_asm jit jit_asm rspjit host))
sh4: $(O)/host-sh4$(X) $(O)/jit-sh4$(X) $(O)/sound-sh4$(X) $(O)/rsp-sh4$(X)
$(O)/sound-sh4$(X): $(addprefix $(O)/sh4$(X)/,soundtest.o alist.o alistf.o alistf_asm.o)
	sh4-linux-gnu-gcc -static -o $@ $^ -lm
$(O)/rsp-sh4$(X): $(filter-out %/host.o,$(SH)) $(O)/sh4$(X)/rsptest.o
	sh4-linux-gnu-gcc -static -o $@ $^ -lm
$(O)/sh4$(X)/rsptest.o: host.c
$(O)/jit-sh4$(X): $(filter-out %/host.o %/jit.o,$(SH)) $(O)/sh4$(X)/jit.o $(O)/sh4$(X)/jittest.o
	sh4-linux-gnu-gcc -static -o $@ $^ -lm
$(O)/sh4$(X)/jittest.o: jit.c host.c Makefile
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc $(F) $(X) -w -c $< -o $@
$(O)/host-sh4$(X): $(SH)
	sh4-linux-gnu-gcc -static -o $@ $^ -lm
$(O)/sh4$(X)/%.o: ../sys/%.c Makefile
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc $(F) $(X) -DRSP_JIT -c $< -o $@
$(O)/sh4$(X)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	sh4-linux-gnu-gcc $(F) $(X) -DRSP_JIT -c $< -o $@
$(O)/sh4$(X)/%.o: ../sys/%.S Makefile ../sys/jit.h
	sh4-linux-gnu-gcc -c $< -o $@
.PHONY: all sh4
-include $(wildcard $(O)/sh4$(X)/*.d)
-include $(wildcard $(O)/pc/*.d)
