# The CD32 on the PC, see host.c. With the recompiler, for qemu-sh4: make sh4
OUT  := ../../build/cd32$(NAME)
MU   := ../../engine/musashi
LZ   := -lz
SYS  := machine poll chip lisa paula cia floppy akiko rawcd disc cpu state
CF   := $(EXTRA) -O2 -g -std=gnu11 -Wall -Wno-parentheses -Wno-misleading-indentation -MMD -MP -I../sys -I$(MU) -I$(OUT)/mu
all: $(OUT)/host
$(OUT)/mu/m68kops.h: $(MU)/m68kmake.c $(MU)/m68k_in.c
	@mkdir -p $(OUT)/mu
	cc -w -O1 -o $(OUT)/mu/make $<
	$(OUT)/mu/make $(OUT)/mu $(MU)/m68k_in.c >/dev/null
$(OUT)/h/%.o: ../sys/%.c $(OUT)/mu/m68kops.h
	@mkdir -p $(OUT)/h
	$(CC) $(CF) -c $< -o $@
$(OUT)/h/host.o: host.c
	@mkdir -p $(OUT)/h
	$(CC) $(CF) -c $< -o $@
$(OUT)/h/m68kcpu.o: $(MU)/m68kcpu.c $(OUT)/mu/m68kops.h
	@mkdir -p $(OUT)/h
	$(CC) $(CF) -w -c $< -o $@
$(OUT)/h/m68kops.o: $(OUT)/mu/m68kops.h
	@mkdir -p $(OUT)/h
	$(CC) $(CF) -w -c $(OUT)/mu/m68kops.c -o $@
$(OUT)/host: $(addprefix $(OUT)/h/,$(addsuffix .o,$(SYS) host m68kcpu m68kops))
	$(CC) $(LF) -o $@ $^ $(LZ) -lm
clean:
	rm -rf $(OUT)
-include $(wildcard $(OUT)/h/*.d)
sh4:
	$(MAKE) NAME=-sh4 CC=sh4-linux-gnu-gcc EXTRA='-DCD32_JIT -DNO_ZLIB $(EXTRA)' LF=-static LZ=
# the recompiler against Musashi; JT=count seed
jit-test: $(OUT)/mu/m68kops.h
	@mkdir -p ../../build/cd32-jit
	sh4-linux-gnu-gcc -static -DCD32_JIT -DSLOW=0 -DRAM_SIZE=0x20000 -O2 -w -std=gnu11 -I../sys -I$(MU) -I$(OUT)/mu -o ../../build/cd32-jit/test jit_test.c $(MU)/m68kcpu.c $(OUT)/mu/m68kops.c -lm
	qemu-sh4-static ../../build/cd32-jit/test $(JT)
# what the AGA chips show
picture-test: $(addprefix $(OUT)/h/,$(addsuffix .o,$(SYS) m68kcpu m68kops))
	$(CC) $(CF) $(LF) -o $(OUT)/picture-test picture_test.c $^ $(LZ) -lm
	$(OUT)/picture-test
.PHONY: all clean sh4 jit-test picture-test
