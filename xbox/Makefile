# The Xbox emulator for the Dreamcast, see README.md.
#
#   source $KOS_BASE/environ.sh && make -C xbox      build/xbox/xbox.elf
#   make -C xbox creator                             program and boot sector for tools/gdicreator
#   make -C xbox/host, make -C xbox/tests            the version for the PC, and the tests of the recompiler
# For tests: KEYS="500:start 900:a", STATS=1, NAME=-x for another name of the result
OUT  := ../build/xbox
OBJ  := $(OUT)/dc$(NAME)
DEFS := $(if $(STATS),-DSTATS=$(STATS)) $(if $(KEYS),'-DKEYS="$(KEYS)"') $(if $(PROFILE),-DPROFILE) $(EXTRA)
FLAGS := $(KOS_CFLAGS) -std=gnu11 -O2 -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-unused-variable -Wno-parentheses -MMD -MP -DDREAMCAST -Isys
OBJS := $(addprefix $(OBJ)/,$(addsuffix .o,krnl fs hw usb apu nv2a gpu vsh vshjit x86 jit jit_asm mem video sound main))
ELF  := $(OUT)/xbox$(NAME).elf
all: $(ELF)
$(ELF): $(OBJS)
	kos-cc -Wl,--wrap=mmu_set_sq_addr -o $@ $^ -lm
	@$(KOS_SIZE) $@ || true
# what is hardly used is small: each KB is missing for the program
$(OBJ)/krnl.o $(OBJ)/main.o $(OBJ)/fs.o $(OBJ)/usb.o: DEFS += -Os
$(OBJ)/gpu.o $(OBJ)/vsh.o: DEFS += -ffast-math
$(OBJ)/%.o: sys/%.c Makefile
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) $(DEFS) -c $< -o $@
$(OBJ)/%.o: sys/%.S Makefile sys/jit.h
	@mkdir -p $(dir $@)
	$(KOS_CC) $(FLAGS) -c $< -o $@
# built apart, so that nothing of a test gets into it
creator:
	$(MAKE) NAME=-creator STATS= KEYS= PROFILE= EXTRA= all
	mkdir -p ../tools/gdicreator/resources/xbox
	$(KOS_OBJCOPY) -O binary -R .stack $(OUT)/xbox-creator.elf ../tools/gdicreator/resources/xbox/1ST_READ.BIN
	$(KOS_BASE)/utils/makeip/makeip -f -g "XBOX" -c "PAPARA" ../tools/gdicreator/resources/xbox/IP.BIN
clean:
	rm -rf $(OBJ) $(ELF)
.PHONY: all creator clean
-include $(OBJS:.o=.d)
