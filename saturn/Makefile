# The Sega Saturn emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C saturn      build/saturn/saturn.elf
#   make -C saturn creator                             program and boot sector for tools/gdicreator
#   make -C saturn NAME=-align ALIGN=1             looks for accesses a real SH-4 refuses, see sys/align.c
#   make -C saturn jit-test                            build/saturn/jit.elf, checks the recompiler
#   make -C saturn/tests                               the reference version for the PC
OUT  := ../build/saturn
Y    := ../engine/yabause
OBJ  := $(OUT)/obj
KEY  := saturn
DEFS := $(if $(INTERPRETER),-DSH2_CORE=1) $(if $(STATS),-DSTATS) $(if $(WHERE),-DSTATS_WHERE) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(STATE),-DSTATE_TEST=$(STATE)) $(if $(STATE_FILE),'-DSTATE_FILE="$(STATE_FILE)"') $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(SUMS),-DSUMS=$(SUMS)) $(if $(LAYOUT),-DFIRST_LAYOUT=$(LAYOUT))
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O3 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -w -MMD -MP \
         -DVERSION='"DC"' -DHAVE_C68K -DOPTIMIZED_DMA -DHAVE_STRCASECMP -DDREAMCAST -I$(Y) -Isys -I$(OBJ) -I$(KOS_PORTS)/include
ifdef ALIGN
OBJ  := $(OUT)/align
FLAGS += -DALIGN -fsanitize=alignment -I$(OBJ)
WRAP := $(foreach f,sq_fast_cpy spu_memload_sq cdrom_read_sectors_ex,-Wl,--wrap=$(f))
endif
CORE := bios cs0 cs1 cs2 scu smpc peripheral vdp1 vdp2 vidshared memory sh2core sh2int error debug m68kcore m68kc68k c68k/c68k c68k/c68kexec
MACH := odd saturn scsp disc pack sh2jit sh2jit_asm m68kjit m68kjit_asm dspjit dspjit_asm
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,$(notdir $(CORE)) $(MACH)))
DC   := video dcdisc sound main $(if $(ALIGN),align)
ELF  := $(OUT)/saturn$(NAME).elf
vpath %.c $(Y) $(Y)/c68k sys tests
vpath %.S sys

all: $(ELF)
MAIN := $(addprefix $(OBJ)/,$(filter-out saturn.o main.o sh2jit.o video.o,$(addsuffix .o,$(notdir $(CORE)) $(MACH) $(DC)))) $(OBJ)/dc$(NAME)/saturn.o $(OBJ)/dc$(NAME)/main.o $(OBJ)/dc$(NAME)/sh2jit.o $(OBJ)/dc$(NAME)/video.o
$(ELF): $(MAIN)
	kos-cc $(WRAP) -o $@ $^ -lkosfat -lm
	@$(KOS_SIZE) $@ 2>/dev/null || true
$(OBJ)/dc$(NAME)/%.o: %.c Makefile $(OBJ)/c68k_ini.inc
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -DPLATFORM_VIDEO $(DEFS) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/$(KEY)
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/$(KEY)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "SATURN EMULATOR" -c "YABAUSE, PAPARA" ../tools/gdicreator/resources/$(KEY)/IP.BIN
jit-test: $(OUT)/jit.elf
$(OUT)/jit.elf: $(OBJS) $(OBJ)/jit.o $(OBJ)/jit68.o $(OBJ)/jitdsp.o
	kos-cc -o $@ $^ -lm
$(OBJ)/c68kexec.o: FLAGS += -O2
$(OBJ)/jit.o $(OBJ)/jit68.o $(OBJ)/jitdsp.o: FLAGS += -DTESTS=$(or $(TESTS),3000) -DFIRST=$(or $(FIRST),0)
$(OBJ)/c68k_ini.inc: $(Y)/c68k/gen68k.c $(Y)/c68k/gen68k.inc
	mkdir -p $(OBJ)
	cc -w -DC68K_GEN -DC68K_FIXED -I$(Y) -o $(OBJ)/gen68k $(Y)/c68k/gen68k.c $(Y)/c68k/c68k.c $(Y)/c68k/c68kexec.c
	cd $(OBJ) && ./gen68k >/dev/null
$(OBJ)/%.o: %.c Makefile $(OBJ)/c68k_ini.inc
	$(KOS_CC) $(FLAGS) -c $< -o $@
$(OBJ)/%.o: %.S Makefile sys/sh2jit.h sys/m68kjit.h | $(OBJ)/c68k_ini.inc
	$(KOS_CC) $(FLAGS) -c $< -o $@
clean:
	rm -rf $(OUT)/obj $(OUT)/*.elf
.PHONY: all creator jit-test clean
-include $(OBJS:.o=.d) $(MAIN:.o=.d)
