# The GameCube emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C gamecube      build/gamecube/gamecube.elf
#   make -C gamecube creator                             program and boot sector for tools/gdicreator
#   make -C gamecube/tests                               the version for the PC, and the tests of the recompiler
# For tests: KEYS="60:start 300:a" presses buttons by the picture, STATS=1 prints what two seconds cost, PROFILE=n where the time goes,
# EXTRA=-DPLACES=64 gives the program only 4 MB at a time
OUT  := ../build/gamecube
OBJ  := $(OUT)/dc$(NAME)
DEFS := $(if $(STATS),-DSTATS) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-unused-function -Wno-parentheses -Wno-format -MMD -MP -DDREAMCAST -DJIT -DCODE_SIZE=1179648 -Isys
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,cpu mem hw gx tex dsp sd font native jit jit_asm tlb pages video sound pack main))
ELF  := $(OUT)/gamecube$(NAME).elf
vpath %.c sys ../saturn/sys
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -Wl,--wrap=mmu_set_sq_addr -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
# the interpreter and the recompiler need numbers as they are: no shortcuts with infinity and NaN
$(OBJ)/cpu.o $(OBJ)/jit.o: FLAGS += -fno-fast-math -fno-single-precision-constant
$(OBJ)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
$(OBJ)/%.o: sys/%.S Makefile sys/jit.h
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/gamecube
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/gamecube/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "GAMECUBE" -c "PAPARA" ../tools/gdicreator/resources/gamecube/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean
-include $(OBJS:.o=.d)
