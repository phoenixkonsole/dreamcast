# The Sega Saturn emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C saturn      build/saturn/saturn.elf
#   make -C saturn creator                             program and boot sector for tools/gdicreator
#   make -C saturn jit-test                            build/saturn/jit.elf, checks the recompiler
#   make -C saturn/tests                               the reference version for the PC
OUT  := ../build/saturn
Y    := ../engine/yabause
OBJ  := $(OUT)/obj
KEY  := saturn
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -w -MMD -MP \
         -DVERSION='"DC"' -DHAVE_C68K -DHAVE_STRCASECMP -DDREAMCAST -I$(Y) -Isys -I$(OBJ) -I$(KOS_PORTS)/include
CORE := bios cs0 cs1 cs2 scu smpc peripheral vdp1 vdp2 vidshared memory sh2core sh2int error debug m68kcore m68kc68k c68k/c68k c68k/c68kexec
MACH := saturn scsp disc sh2jit sh2jit_asm
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,$(notdir $(CORE)) $(MACH)))
vpath %.c $(Y) $(Y)/c68k sys tests
vpath %.S sys

jit-test: $(OUT)/jit.elf
$(OUT)/jit.elf: $(OBJS) $(OBJ)/jit.o
	kos-cc -o $@ $^ -lm
$(OBJ)/jit.o: FLAGS += -DTESTS=$(or $(TESTS),3000) -DFIRST=$(or $(FIRST),0)
$(OBJ)/c68k_ini.inc:
	mkdir -p $(OBJ)
	cc -w -DC68K_GEN -I$(Y) -o $(OBJ)/gen68k $(Y)/c68k/gen68k.c $(Y)/c68k/c68k.c $(Y)/c68k/c68kexec.c
	cd $(OBJ) && ./gen68k >/dev/null
$(OBJ)/%.o: %.c Makefile $(OBJ)/c68k_ini.inc
	$(KOS_CC) $(FLAGS) -c $< -o $@
$(OBJ)/%.o: %.S Makefile sys/sh2jit.h | $(OBJ)/c68k_ini.inc
	$(KOS_CC) $(FLAGS) -c $< -o $@
clean:
	rm -rf $(OUT)/obj $(OUT)/*.elf
.PHONY: jit-test clean
-include $(OBJS:.o=.d)
