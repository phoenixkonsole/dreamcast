# The PS2 emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C ps2      build/ps2/ps2.elf
#   make -C ps2 creator                             program and boot sector for tools/gdicreator
#   make -C ps2/tests                               the version for the PC, and the tests of the recompiler
# For tests: KEYS="60:start 300:x" presses buttons by the picture, STATS=1 prints what two seconds cost, PROFILE=n where the time goes
OUT  := ../build/ps2
OBJ  := $(OUT)/dc$(NAME)
DEFS := $(if $(STATS),-DSTATS) $(if $(PROFILE),-DPROFILE=$(PROFILE)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -ffast-math -fsingle-precision-constant -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-parentheses -Wno-format -Wno-restrict -MMD -MP -DDREAMCAST -DJIT -DCODE_SIZE=1179648 -Isys
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,ee native machine origin kernel iop iopk gs vif vu ipu mpeg film jit vujit jit_asm tlb pages video sound pack main))
ELF  := $(OUT)/ps2$(NAME).elf
vpath %.c sys ../saturn/sys
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -Wl,--wrap=mmu_set_sq_addr -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
$(OBJ)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
$(OBJ)/%.o: sys/%.S Makefile sys/jit.h
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -c $< -o $@
creator: all
	mkdir -p ../tools/gdicreator/resources/ps2
	$(KOS_OBJCOPY) -O binary -R .stack $(ELF) ../tools/gdicreator/resources/ps2/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "PS2" -c "PAPARA" ../tools/gdicreator/resources/ps2/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean
-include $(OBJS:.o=.d)
