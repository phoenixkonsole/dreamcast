# The Atari Jaguar emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C jaguar      build/jaguar/jaguar.elf
#   make -C jaguar creator                             program and boot sector for tools/gdicreator
#   make -C jaguar/tests                               the version for the PC
# For tests: STATS=1, KEYS="300:a 500:pause", PROFILE=n, TOUR=n (sys/main.c), INTERPRETER=1: without the recompilers. NAME=-x: apart from the others
OUT  := ../build/jaguar
OBJ  := $(OUT)/dc$(NAME)
Y    := ../engine/yabause/c68k
KEY  := jaguar
DEFS := $(if $(INTERPRETER),,-DJIT -DJIT68) $(if $(STATS),-DSTATS) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(TOUR),-DTOUR=$(TOUR)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -Wall -Wno-parentheses -Wno-misleading-indentation -Wno-unused -Wno-stringop-truncation -Wno-format-truncation -MMD -MP -DDREAMCAST -DC68K_JAGUAR -Isys -I$(OBJ)
JITS := rjit rjit_asm m68kjit m68kjit_asm
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,machine bus risc blitter op cd state cpu c68k c68kexec video sound drive main $(if $(INTERPRETER),,$(JITS))))
ELF  := $(OUT)/jaguar$(NAME).elf
vpath %.c sys $(Y)
vpath %.S sys
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
$(OBJ)/c68k_ini.inc: $(Y)/gen68k.c $(Y)/gen68k.inc
	@mkdir -p $(OBJ)
	cc -w -DC68K_GEN -DC68K_JAGUAR -I$(Y)/.. -o $(OBJ)/gen68k $(Y)/gen68k.c $(Y)/c68k.c $(Y)/c68kexec.c
	cd $(OBJ) && ./gen68k >/dev/null
$(OBJ)/c68k.o $(OBJ)/c68kexec.o $(OBJ)/cpu.o: FLAGS += -w
$(OBJ)/op.o $(OBJ)/blitter.o: FLAGS += -O3
$(OBJ)/%.o: %.c Makefile $(OBJ)/c68k_ini.inc
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
$(OBJ)/%.o: %.S Makefile $(OBJ)/c68k_ini.inc
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/$(KEY)
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/$(KEY)/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "JAGUAR EMULATOR" -c "PAPARA" ../tools/gdicreator/resources/$(KEY)/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean
-include $(OBJS:.o=.d)
