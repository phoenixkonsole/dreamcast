# The PSP emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C psp      build/psp/psp.elf
#   make -C psp creator                             program and boot sector for tools/gdicreator
#   make -C psp/tests                               the version for the PC, and the tests of the recompiler
# For tests: KEYS="60:start 300:cross" presses buttons by the picture, STATS=1 prints what a second costs, PROFILE=n where it goes in the seconds before n, INTERPRETER=1
OUT  := ../build/psp
OBJ  := $(OUT)/dc$(NAME)
DEFS := $(if $(STATS),-DSTATS=$(STATS)) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(INTERPRETER),-DINTERPRETER) $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-parentheses -Wno-format-truncation -MMD -MP -DDREAMCAST -Isys
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,cpu native kernel loader io hle sound_hle ge quake own lua jit jit_asm tlb corner pages video sound pack main))
ELF  := $(OUT)/psp$(NAME).elf
vpath %.c sys ../saturn/sys
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -Wl,--wrap=mmu_set_sq_addr,--wrap=genwait_wait -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
TEXT = '$(subst ',,$(DEFS))'
# other options: everything once more
FORCE:
$(OBJ)/options: FORCE
	@mkdir -p $(OBJ); printf '%s' $(TEXT) | cmp -s - $@ || printf '%s' $(TEXT) > $@
$(OBJ)/%.o: %.c Makefile $(OBJ)/options
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
$(OBJ)/%.o: sys/%.S Makefile sys/jit.h
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/psp
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/psp/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "PSP" -c "PAPARA" ../tools/gdicreator/resources/psp/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean FORCE
-include $(OBJS:.o=.d)
